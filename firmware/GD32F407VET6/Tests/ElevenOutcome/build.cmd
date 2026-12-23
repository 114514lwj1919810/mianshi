@echo off
call "C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvars64.bat" >nul
if errorlevel 1 exit /b 1
pushd "%~dp0..\.."
if not exist Tests\ElevenOutcome\out mkdir Tests\ElevenOutcome\out
cl /nologo /std:c11 /utf-8 /D ELEVEN_HOST_TEST /I User /I Protocol /I Tests\ElevenOutcome /I Bsp /I Service Tests\ElevenOutcome\test_eleven.c Tests\ElevenOutcome\test_link.c Service\race_link.c User\game_authority.c User\game_settings.c User\winner_control.c User\settings_flash.c Protocol\protocol_builder.c Protocol\machine_protocol.c /FoTests\ElevenOutcome\out\ /FeTests\ElevenOutcome\out\test_eleven.exe
if errorlevel 1 (popd & exit /b 1)
Tests\ElevenOutcome\out\test_eleven.exe
if errorlevel 1 (popd & exit /b 1)
cl /nologo /std:c11 /utf-8 /D AUDIO_HOST_TEST /I User /I Service Tests\ElevenOutcome\test_audio.c Service\race_audio.c /FoTests\ElevenOutcome\out\ /FeTests\ElevenOutcome\out\test_audio.exe
if errorlevel 1 (popd & exit /b 1)
Tests\ElevenOutcome\out\test_audio.exe
if errorlevel 1 (popd & exit /b 1)
cl /nologo /std:c11 /utf-8 /I User /I Protocol /I Tests\ElevenOutcome /I Service /I Bsp Tests\ElevenOutcome\test_audio_config.c Protocol\machine_protocol.c User\game_settings.c /FoTests\ElevenOutcome\out\ /FeTests\ElevenOutcome\out\test_audio_config.exe
if errorlevel 1 (popd & exit /b 1)
Tests\ElevenOutcome\out\test_audio_config.exe
if errorlevel 1 (popd & exit /b 1)
cl /nologo /std:c11 /utf-8 /D ELEVEN_HOST_TEST /I User /I Tests\ElevenOutcome /I Bsp Tests\ElevenOutcome\test_cash.c User\settings_flash.c User\game_authority.c User\game_settings.c User\winner_control.c /FoTests\ElevenOutcome\out\ /FeTests\ElevenOutcome\out\test_cash.exe
if errorlevel 1 (popd & exit /b 1)
Tests\ElevenOutcome\out\test_cash.exe
set result=%errorlevel%
popd
exit /b %result%
