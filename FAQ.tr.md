# SSS

**NVIDIA ShadowPlay / OBS kaydımda neden iki ses parçası var?**
NVIDIA'nın kayıt aracı ve OBS Studio (çok parçalı ses açıkken) oyun sesiyle mikrofonunu karıştırmak yerine aynı dosyaya iki ayrı parça olarak kaydeder. Çoğu oynatıcı bunlardan yalnız birini seçmene izin verir.

**İki parçayı videoyu yeniden kodlamadan karıştırabilir miyim?**
Evet, zaten amaç bu: EchoPlay video oynamaya devam ederken yalnız ses filtre grafiğini yeniden kurar. Hiçbir şey dışa aktarılmaz ya da yeniden kodlanmaz.

**Parçalarımın adı neden "System sounds" ve "Microphone"?**
NVIDIA kayıt aracı dosyanın içinde onlara bu adları verir. EchoPlay, kayıt aracının ya da dosyayı yapan kişinin yazdığı adı olduğu gibi gösterir.
