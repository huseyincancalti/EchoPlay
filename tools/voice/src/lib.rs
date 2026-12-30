//! DeepFilterNet 3 as a LADSPA plugin, for FFmpeg's `ladspa` filter inside EchoPlay's libmpv: "Clean" for a voice.
//!
//! DeepFilterNet's own plugin works on a thread of its own and lets its delay grow when that falls behind: right for a live
//! microphone, wrong here, where a clip is written many times faster than it plays. This one works in the caller's time and
//! is always 1920 samples late, so the caller can take exactly that off again.
//!
//! Stereo in and out at 48 kHz. A microphone recorded on two equal channels is worked out once.
//!
//! Beside it three small ones for the loudness boost, which is worked out before the cleaning but put on after it (Mixer.cpp,
//! levelledGraph): "mark" makes a constant, "unmark" divides by what became of it, "remark" multiplies with that.

use df::tract::{DfParams, DfTract, RuntimeParams};
use ndarray::Array2;
use std::collections::VecDeque;
use std::ffi::{c_char, c_int, c_ulong, c_void};
use std::panic::{catch_unwind, AssertUnwindSafe};
use std::ptr;
use std::sync::{Mutex, MutexGuard, OnceLock, PoisonError};

const RATE: c_ulong = 48000;
const HOP: usize = 480;
const BEHIND: usize = 3; // blocks the model is late, beside the one that is being filled
const WARM: usize = 20; // blocks a channel that starts late is given first

struct Channel {
    model: Option<DfTract>, // None: it could not be made, and the sound passes as it is, as late as the model would be
    last: VecDeque<Array2<f32>>,
    noisy: Array2<f32>,
    clean: Array2<f32>,
    noise: u32,
}

// Not the crate's own defaults: with those a loud, clear word skips a stage and comes out 6 dB too quiet (measured).
fn params() -> RuntimeParams {
    RuntimeParams::default_with_ch(1).with_thresholds(-15.0, 35.0, 35.0)
}

// Reading the model takes 0.3 to 0.5 s, and mpv makes its filters anew after every change in the mixer: it is read once, each
// channel gets a copy. FFmpeg unloads the plugin with its last filter, which would forget the model, so the plugin stays loaded.
struct Fresh(Option<DfTract>);
unsafe impl Send for Fresh {} // see locked()
static FRESH: OnceLock<Mutex<Fresh>> = OnceLock::new();

// Copies share two of the crate's buffers (Rc), filled anew for every block: only one copy works, or goes, at a time. A player
// and a save beside it are on two threads. (A second DfTract::init() would part them, but doubles a delay inside: another sound.)
fn locked() -> Option<MutexGuard<'static, Fresh>> {
    FRESH.get().map(|fresh| fresh.lock().unwrap_or_else(PoisonError::into_inner))
}

#[link(name = "kernel32")]
extern "system" {
    fn GetModuleHandleExW(flags: u32, address: *const c_void, module: *mut *mut c_void) -> c_int;
}

fn fresh_model() -> Option<DfTract> {
    let fresh = FRESH.get_or_init(|| {
        let mut module = ptr::null_mut();
        // GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_PIN
        unsafe { GetModuleHandleExW(4 | 1, ladspa_descriptor as *const c_void, &mut module) };
        let model = catch_unwind(|| DfTract::new(DfParams::default(), &params()).ok());
        Mutex::new(Fresh(model.ok().flatten().filter(|m| m.hop_size == HOP)))
    });
    let copy = fresh.lock().unwrap_or_else(PoisonError::into_inner).0.clone();
    copy
}

impl Channel {
    fn new() -> Self {
        let model = fresh_model();
        Channel { model, noisy: Array2::zeros((1, HOP)), clean: Array2::zeros((1, HOP)), noise: 1, last: vec![Array2::zeros((1, HOP)); BEHIND].into() }
    }
    fn work(&mut self) {
        let Channel { model, noisy, clean, noise, last } = self;
        last.push_back(noisy.clone());
        let late = last.pop_front();
        // The model leaves out a block of near silence, and its inner delay with it: a rest of the last word would come after the
        // pause. So there is never none: a noise at -66 dB, which it takes away itself.
        if noisy.iter().map(|x| x * x).sum::<f32>() < 2e-7 * HOP as f32 {
            for x in noisy.iter_mut() {
                *noise = noise.wrapping_mul(1664525).wrapping_add(1013904223);
                *x += (*noise as f32 / u32::MAX as f32 - 0.5) * 1.7e-3;
            }
        }
        let done = match model {
            Some(m) => {
                let _one = locked();
                catch_unwind(AssertUnwindSafe(|| m.process(noisy.view(), clean.view_mut()).is_ok())).unwrap_or(false)
            }
            None => false,
        };
        if let (false, Some(late)) = (done, late) {
            clean.assign(&late);
        }
    }
}

struct Voice {
    ports: [*mut f32; 4], // left in, right in, left out, right out
    left: Channel,
    right: Channel,
    apart: bool, // the two sides were different once: from then on each is worked out
    before: VecDeque<[f32; HOP]>, // the last blocks, while they are the same
    input: [[f32; HOP]; 2],
    output: [[f32; HOP]; 2],
    at: usize,
}

impl Voice {
    fn block(&mut self) {
        let same = self.input[0].iter().zip(&self.input[1]).all(|(l, r)| (l - r).abs() < 1e-5);
        for (to, from) in self.left.noisy.iter_mut().zip(&self.input[0]) {
            *to = *from;
        }
        self.left.work();
        for (to, from) in self.output[0].iter_mut().zip(self.left.clean.iter()) {
            *to = *from;
        }
        if same && !self.apart {
            self.output[1] = self.output[0];
            if self.before.len() == WARM {
                self.before.pop_front();
            }
            self.before.push_back(self.input[1]);
            return;
        }
        let right = &mut self.right;
        if !self.apart {
            // As if it had listened all along, or it would begin with silence.
            self.apart = true;
            for block in self.before.drain(..) {
                right.noisy.iter_mut().zip(&block).for_each(|(to, from)| *to = *from);
                right.work();
            }
        }
        for (to, from) in right.noisy.iter_mut().zip(&self.input[1]) {
            *to = *from;
        }
        right.work();
        for (to, from) in self.output[1].iter_mut().zip(right.clean.iter()) {
            *to = *from;
        }
    }
}

unsafe extern "C" fn instantiate(_: *const Descriptor, rate: c_ulong) -> *mut c_void {
    if rate != RATE {
        return ptr::null_mut();
    }
    Box::into_raw(Box::new(Voice {
        ports: [ptr::null_mut(); 4],
        left: Channel::new(),
        right: Channel::new(),
        apart: false,
        before: VecDeque::with_capacity(WARM),
        input: [[0.0; HOP]; 2],
        output: [[0.0; HOP]; 2],
        at: 0,
    })) as *mut c_void
}

unsafe extern "C" fn connect_port(handle: *mut c_void, port: c_ulong, data: *mut f32) {
    if let Some(place) = (*(handle as *mut Voice)).ports.get_mut(port as usize) {
        *place = data;
    }
}

unsafe extern "C" fn run(handle: *mut c_void, samples: c_ulong) {
    let voice = &mut *(handle as *mut Voice);
    if voice.ports.iter().any(|p| p.is_null()) {
        return;
    }
    for i in 0..samples as usize {
        for ch in 0..2 {
            let sample = *voice.ports[ch].add(i);
            voice.input[ch][voice.at] = if sample.is_finite() { sample } else { 0.0 };
            *voice.ports[ch + 2].add(i) = voice.output[ch][voice.at];
        }
        voice.at += 1;
        if voice.at == HOP {
            voice.at = 0;
            voice.block();
        }
    }
}

unsafe extern "C" fn cleanup(handle: *mut c_void) {
    let _one = locked();
    drop(Box::from_raw(handle as *mut Voice));
}

const MARK: f32 = 0.001; // far below any sound, so it never decides how much is boosted

struct Marks {
    ports: [*mut f32; 5], // left, right and the mark in, left and right out; for "mark" the third is its output
    each: fn(f32, f32) -> f32,
}

unsafe extern "C" fn marks_make(descriptor: *const Descriptor, _: c_ulong) -> *mut c_void {
    let each: fn(f32, f32) -> f32 = match (*descriptor).id {
        ID_UNMARK => |x, mark| x / mark.max(1e-9) * MARK,
        _ => |x, mark| x * mark / MARK,
    };
    Box::into_raw(Box::new(Marks { ports: [ptr::null_mut(); 5], each })) as *mut c_void
}

unsafe extern "C" fn marks_connect(handle: *mut c_void, port: c_ulong, data: *mut f32) {
    if let Some(place) = (*(handle as *mut Marks)).ports.get_mut(port as usize) {
        *place = data;
    }
}

unsafe extern "C" fn mark_run(handle: *mut c_void, samples: c_ulong) {
    let to = (*(handle as *mut Marks)).ports[2];
    for i in 0..if to.is_null() { 0 } else { samples as usize } {
        *to.add(i) = MARK;
    }
}

unsafe extern "C" fn marks_run(handle: *mut c_void, samples: c_ulong) {
    let Marks { ports: [left, right, mark, left_out, right_out], each } = *(handle as *mut Marks);
    if [left, right, mark, left_out, right_out].iter().any(|p| p.is_null()) {
        return;
    }
    for i in 0..samples as usize {
        let (l, r, m) = (*left.add(i), *right.add(i), *mark.add(i));
        *left_out.add(i) = each(l, m);
        *right_out.add(i) = each(r, m);
    }
}

unsafe extern "C" fn marks_cleanup(handle: *mut c_void) {
    drop(Box::from_raw(handle as *mut Marks));
}

// ladspa.h 1.1
#[repr(C)]
struct Hint {
    kind: c_int,
    lower: f32,
    upper: f32,
}
#[repr(C)]
pub struct Descriptor {
    id: c_ulong,
    label: *const c_char,
    properties: c_int,
    name: *const c_char,
    maker: *const c_char,
    copyright: *const c_char,
    port_count: c_ulong,
    ports: *const c_int,
    port_names: *const *const c_char,
    hints: *const Hint,
    data: *mut c_void,
    instantiate: Option<unsafe extern "C" fn(*const Descriptor, c_ulong) -> *mut c_void>,
    connect_port: Option<unsafe extern "C" fn(*mut c_void, c_ulong, *mut f32)>,
    activate: Option<unsafe extern "C" fn(*mut c_void)>,
    run: Option<unsafe extern "C" fn(*mut c_void, c_ulong)>,
    run_adding: Option<unsafe extern "C" fn(*mut c_void, c_ulong)>,
    set_run_adding_gain: Option<unsafe extern "C" fn(*mut c_void, f32)>,
    deactivate: Option<unsafe extern "C" fn(*mut c_void)>,
    cleanup: Option<unsafe extern "C" fn(*mut c_void)>,
}
struct Shared<T>(T);
unsafe impl<T> Sync for Shared<T> {} // never written

const IN: c_int = 1 | 8; // LADSPA_PORT_INPUT | LADSPA_PORT_AUDIO
const OUT: c_int = 2 | 8;
static PORTS: [c_int; 4] = [IN, IN, OUT, OUT];
static NAMES: Shared<[*const c_char; 4]> = Shared([c"Left in".as_ptr(), c"Right in".as_ptr(), c"Left out".as_ptr(), c"Right out".as_ptr()]);
static HINTS: [Hint; 5] = [const { Hint { kind: 0, lower: 0.0, upper: 0.0 } }; 5];
const ID_UNMARK: c_ulong = 0x4552;
static MARK_PORTS: [c_int; 5] = [IN, IN, IN, OUT, OUT];
static MARK_NAMES: Shared<[*const c_char; 5]> = Shared([c"Left in".as_ptr(), c"Right in".as_ptr(), c"Mark".as_ptr(), c"Left out".as_ptr(), c"Right out".as_ptr()]);
const fn marks(id: c_ulong, label: *const c_char, name: *const c_char, ports: *const c_int, port_count: c_ulong, run: unsafe extern "C" fn(*mut c_void, c_ulong)) -> Shared<Descriptor> {
    Shared(Descriptor {
        id,
        label,
        properties: 2,
        name,
        maker: c"EchoPlay".as_ptr(),
        copyright: c"MIT".as_ptr(),
        port_count,
        ports,
        port_names: MARK_NAMES.0.as_ptr(),
        hints: HINTS.as_ptr(),
        data: ptr::null_mut(),
        instantiate: Some(marks_make),
        connect_port: Some(marks_connect),
        activate: None,
        run: Some(run),
        run_adding: None,
        set_run_adding_gain: None,
        deactivate: None,
        cleanup: Some(marks_cleanup),
    })
}
static ONE_PORTS: [c_int; 3] = [IN, IN, OUT];
static MARKS: [Shared<Descriptor>; 3] = [
    marks(0x4551, c"mark".as_ptr(), c"EchoPlay mark".as_ptr(), ONE_PORTS.as_ptr(), 3, mark_run),
    marks(ID_UNMARK, c"unmark".as_ptr(), c"EchoPlay unmark".as_ptr(), MARK_PORTS.as_ptr(), 5, marks_run),
    marks(0x4553, c"remark".as_ptr(), c"EchoPlay remark".as_ptr(), MARK_PORTS.as_ptr(), 5, marks_run),
];
static DESCRIPTOR: Shared<Descriptor> = Shared(Descriptor {
    id: 0x4550, // of no registry
    label: c"voice".as_ptr(),
    properties: 2, // LADSPA_PROPERTY_INPLACE_BROKEN
    name: c"EchoPlay voice (DeepFilterNet 3)".as_ptr(),
    maker: c"EchoPlay".as_ptr(),
    copyright: c"MIT; DeepFilterNet: Hendrik Schroeter, MIT or Apache-2.0".as_ptr(),
    port_count: 4,
    ports: PORTS.as_ptr(),
    port_names: NAMES.0.as_ptr(),
    hints: HINTS.as_ptr(),
    data: ptr::null_mut(),
    instantiate: Some(instantiate),
    connect_port: Some(connect_port),
    activate: None,
    run: Some(run),
    run_adding: None,
    set_run_adding_gain: None,
    deactivate: None,
    cleanup: Some(cleanup),
});

#[no_mangle]
pub extern "C" fn ladspa_descriptor(index: c_ulong) -> *const Descriptor {
    match index {
        0 => &DESCRIPTOR.0,
        _ => MARKS.get(index as usize - 1).map_or(ptr::null(), |d| &d.0),
    }
}
