# Home tests (9.5.0)

Home's decisions without Home, a host or a window: when the question about the host's link is asked (`app/gui/LinkAsk.qml`, the real
component) and what Stop may quit (`_stopRunning` and `askStopRunning`, read from `app/gui/HomeScreen.qml` and run as they are).

```powershell
$env:QML_XHR_ALLOW_FILE_READ = '1'; $env:QT_QPA_PLATFORM = 'offscreen'
C:\Qt\6.12.1\msvc2022_64\bin\qmltestrunner.exe -input tests\home
```
