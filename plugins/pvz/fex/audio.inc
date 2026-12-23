// BASS 2.2 subset. Report unavailable devices and codecs to the caller.
// Never advertise an active sample or a playing channel without a decoder.
case BASS_GetVersion:
return finish(0x02020000);
case BASS_ErrorGetCode:
return finish(audioError);
case BASS_Init:
if (audioReady) {
    audioError = 14;
    return finish(0);
}
if (a(1) != 0) {
    audioError = 3;
    return finish(0);
}
audioError = 0;
audioReady = true;
return finish(1);
case BASS_Free:
case BASS_Stop:
case BASS_Start:
if (!audioReady) {
    audioError = 8;
    return finish(0);
}
audioError = 0;
if (c == BASS_Free)
    audioReady = false;
return finish(1);
case BASS_SetConfig:
audioConfig[a(1)] = a(2);
return finish(1);
case BASS_GetConfig:
return finish(audioConfig[a(1)]);
case BASS_SetGlobalVolumes:
for (Word i = 1; i <= 3; ++i)
    audioConfig[3 + i] = a(i);
return finish(1);
case BASS_SetVolume:
volume = std::min(100u, a(1));
return finish(1);
case BASS_GetVolume:
return finish(volume);
case BASS_MusicLoad:
case BASS_StreamCreateFile:
case BASS_SampleLoad:
case BASS_PluginLoad:
audioError = audioReady ? 41 : 8;
return finish(0);
case BASS_ChannelGetLength:
case BASS_ChannelGetPosition:
s.gregs[2] = ~0u;
audioError = 5;
return finish(~0u);
case BASS_MusicGetOrders:
case BASS_MusicGetOrderPosition:
case BASS_ChannelGetData:
case BASS_ChannelGetLevel:
audioError = 5;
return finish(~0u);
case BASS_GetInfo:
case BASS_MusicFree:
case BASS_ChannelStop:
case BASS_ChannelIsActive:
case BASS_ChannelPlay:
case BASS_ChannelPause:
case BASS_ChannelSetPosition:
case BASS_ChannelSetAttributes:
case BASS_ChannelGetAttributes:
case BASS_MusicSetAttribute:
case BASS_MusicGetAttribute:
case BASS_StreamFree:
case BASS_SampleFree:
case BASS_SampleStop:
case BASS_SampleGetChannel:
case BASS_SampleGetInfo:
case BASS_SampleSetInfo:
case BASS_ChannelSetFlags:
case BASS_ChannelSlideAttributes:
case BASS_ChannelIsSliding:
case BASS_ChannelPreBuf:
case BASS_ChannelSetSync:
case BASS_ChannelRemoveSync:
case BASS_ChannelSetFX:
case BASS_ChannelRemoveFX:
case BASS_FXGetParameters:
case BASS_FXSetParameters:
audioError = audioReady ? 5 : 8;
return finish(0);
