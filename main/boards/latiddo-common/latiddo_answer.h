#ifndef LATIDDO_ANSWER_H
#define LATIDDO_ANSWER_H

// What happened during each spoken answer, for the diary (latiddo_trace, 0.6.9). The test
// Waveshare cut its answers on battery and went to «Escuchando»: the diary showed the server's TTS
// stop, but not why. Now, per answer:
//   battery_mv       on battery, the voltage when it starts (the 1 s average of latiddo_power)
//   battery_min_mv   the lowest voltage while it played (a fast reading every 20 ms, the board's
//                    SetFastMillivolts), so a dip on the loud peaks shows
//   audio_lost       voice packets that never came (a gap in the UDP sequence, mqtt_protocol)
//   audio_old        voice packets that came late or twice (dropped)
//   limiter_db10     on battery, the largest cut of a peak (latiddo_audio_out), tenths of a dB
//   heard_speaking   the server recognised speech while the robot was talking (characters): it
//                    took something for the user's voice and cut the answer
// and, when a conversation opens, rssi (the Wi-Fi signal) and listen_mode (0 auto, 1 manual,
// 2 realtime: it listens while it talks).
namespace latiddo_answer {

void Start();                       // TTS start (application task)
void End();                         // speaking left, for any reason (application task)
void AudioLost(int packets);        // any task
void AudioOld();
void Limited(int db10);             // the audio output task
void Heard(int chars, bool while_speaking);  // a recognised sentence (stt)
void ChannelOpened();               // the conversation's audio channel: the Wi-Fi signal

}  // namespace latiddo_answer

#endif  // LATIDDO_ANSWER_H
