# HAL 9000 Mini: xiaozhi-style rearchitecture plan

Status: planning only, nothing built or verified yet (2026-11-14).

## Goal

Match the AIPI Lite / Evo experience (wake word, fast streaming replies, barge-in, cloned
HAL voice) on the existing Waveshare ESP32-S3-Touch-AMOLED-1.75, with a better LLM than the
AIPI free tier, plus memory and tunable voice and personality. An external speaker is planned.

## Why the current firmware is slow

It records a full clip, POSTs it to Whisper, waits for Claude, waits for ElevenLabs, downloads
the audio, then plays it. Every stage blocks on the previous one, and the trigger is a tap.

## Target architecture

The device becomes a thin client; all intelligence moves to a self-hosted server.

| Layer | Pick | Notes |
|---|---|---|
| Device | Stock `xiaozhi-esp32` firmware | On-device wake word, echo cancellation, Opus over WebSocket |
| Server | `xiaozhi-esp32-server` in Docker on Proxmox | Speaks the device protocol; providers are Python plugins |
| Speech-to-text | Deepgram streaming, or local Whisper/Parakeet with a GPU | Needs streaming partial transcripts |
| LLM | Claude Opus 5.5 (`claude-opus-5-5`), `effort: low`, native Anthropic SDK | Streaming, prompt caching, tools; fast mode optional |
| TTS | ElevenLabs Flash with a HAL clone, WebSocket streaming | Existing Piper `hal.onnx` is the local fallback |

Keep the pipeline cascaded (speech-to-text, LLM, TTS). Speech-to-speech models have fixed
voices, so they lose the HAL clone.

What matters most for feel, in order: turn detection, streaming at every stage, barge-in,
LLM time to first token.

## Memory

- Within a conversation: rolling history; persona prompt and profile as a cached prefix.
- Profile: a markdown file of durable facts, injected into the system prompt and rewritten by
  a background job after each conversation.
- Recall: a search tool over past transcripts, called only when something old is referenced.

## Tuning

- Personality: system prompt in a file on the server, reloaded per session. Voice rules:
  short by default, no markdown, depth when asked.
- Voice: ElevenLabs stability, similarity, style and speed. HAL wants high stability, low
  style, slightly slow.

## Steps

1. Flash stock xiaozhi firmware on the Waveshare and test against the hosted xiaozhi.me backend.
2. Stand up `xiaozhi-esp32-server` and point the device at it.
3. Write the Anthropic LLM provider and, if missing, the ElevenLabs streaming TTS provider.
4. Add memory (profile file, background extraction, recall tool).
5. Port the HAL eye to the xiaozhi firmware (ESP-IDF, LVGL 9) as a custom display class driven
   by the idle/listening/speaking states.
6. External speaker.

Most of the current `src/` (cloud clients, audio record and playback) is retired. The eye
design, the HAL persona prompt and the Piper voice carry over.

## External speaker

- Easiest: a larger 4-8 ohm driver on the onboard speaker header. Better sound, not loud.
- Louder: I2S to a MAX98357A, or codec output to a powered speaker.
- Mount it facing away from the mics; a loud nearby speaker makes echo cancellation harder.

## Unverified assumptions

- That `xiaozhi-esp32` has a board definition for this exact Waveshare board (from memory).
- That the AIPI Evo runs xiaozhi firmware like the AIPI Lite.
- Which speech-to-text, LLM and TTS providers `xiaozhi-esp32-server` ships with.
- Opus 5.5 time to first token on real voice turns; thinking cannot be disabled on it.
  Fallback is Sonnet 5.5 with thinking off.

## Open questions

- Is there a GPU on the Proxmox cluster? Decides local versus cloud speech-to-text and TTS.
- How loud does the external speaker need to be?
