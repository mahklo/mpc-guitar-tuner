# Guitar Tuner for MPC

A chromatic guitar tuner effect for Akai MPC standalone hardware, including the MPC Sample
(as a Knob FX) and custom firmware such as Melodee. Audio passes through unchanged; the plugin
reads the pitch of its input with the YIN algorithm and shows it as parameter values.

| Knob | Shows |
|---|---|
| Note | Nearest note, such as `E2` (`--` when there is no signal) |
| Tune | `in tune`, `-7 flat` or `+12 sharp` |
| Freq | Detected frequency, such as `82.4Hz` |
| Shift: A4 Ref | Reference pitch, 430 to 450 Hz (default 440) |
| Shift: Mute | Silences the output while you tune |

Put it on the input (for example as an Input FX) and play one string at a time.

## Install

Download `Guitar-Tuner-<version>-mpc-sdk.zip` from the Releases page and copy the
`Kham Ornta - VST - Guitar Tuner` folder into a folder named `VST2 Plugins` at the top of an SD card
or USB drive (MPC OS 3.10.1+ with External Plugin Support on; MPC Sample firmware 1.4+ with
Custom Plug-In Support on), or into `Melodee/Plugins` for Melodee.

## Status

Tested on an MPC Sample running Melodee firmware. It should work on other firmwares as well (the stock
MPC Sample firmware 1.4+ as a Knob FX, and other MPCs on MPC OS 3.10.1+), but those have not been tested.
The pitch detection was also checked natively with synthetic tones (E2, A2, G3 and E4 read as in tune; a
note 20 cents flat reads `-20 flat`). Reports are welcome.

## Build

Built with [Akai's MPC Plugin SDK](https://github.com/inmusic-software/mpc-plugin-builder-sdk).
Copy this folder to `plugins/GuitarTuner` in the SDK and run `python3 tools/build.py plugins/GuitarTuner`.

## License

MIT, see `LICENSE`.
