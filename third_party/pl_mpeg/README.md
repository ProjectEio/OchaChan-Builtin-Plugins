# PL_MPEG

Source [phoboslab/pl_mpeg](https://github.com/phoboslab/pl_mpeg/tree/c871f2be022ece7ef4f64230b4fb8e1fb9eb6023).

The Taskforce and GEM plugins use the MIT-licensed single header to decode MPEG-1 video and MPEG audio from in-memory game data. File and network access are disabled in this decoder.

The local end-of-stream fix in `plm_video_decode` emits the pending reference picture when a stream ends in a B picture in decoding order. The check in `tests/gem_movie.cpp` compares playback and rewind with the frame counts reported by FFmpeg.
