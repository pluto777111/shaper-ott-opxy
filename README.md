# Shaper + Track OTT for OP–XY

A standalone instrument-track insert for OP–XY OS 1.2.1. Choose **Shaper**, **Track OTT**, or **bypass** on each track. Up to four tracks can have an insert enabled. The insert sits after the instrument filter, before the fader and sends. The Mix page and send effects use stock processing.

## Integrated build update · December 15, 2026

The current integrated source has three selectable instrument-track inserts: **Shaper**, **Track OTT**, and **Gate**, along with per-track bypass and saved settings. **Shift + click encoder 3** cycles Shaper → OTT → Gate. Gate has two pages. The first covers the pattern, step count and step edit, rate, length, swing, envelope and depth. The second covers filter, phaser, pan and output.

The installation and controls below describe the existing public Shaper + Track OTT prerelease. Gate is confirmed in the integrated source. A standalone update with Gate and its independent build verification are pending.

## Install

This experimental build is for the exact stock OP–XY OS **1.2.1**. Back up your OP–XY and keep the stock firmware for recovery. The build uses your own stock image and produces a replacement firmware package on your computer. Installing it over another custom firmware replaces that firmware, including its custom machines.

1. Download the [latest prerelease source](https://github.com/pluto777111/shaper-ott-opxy/releases) and extract it. Install Git and Python 3.11 or newer. The builder downloads the pinned tools on Apple silicon and Windows x64. For Linux x64, build the Open-XY toolchain and pass its directory with `--toolchain`.
2. Use the Open-XY guide to enter the dev menu and copy **`/upgrade/firmware/blackfin/bin/os.ldr`** from your stock 1.2.1 OP–XY. Keep that copy outside the source folder. [Open-XY stock firmware and toolchain guide](https://github.com/etcetc000/open-xy/blob/1059d7ae510f6615bb988b99433f5817a9c36d83/docs/build.md)
3. From the extracted source directory, build to a new folder outside your checkout. On Windows use `py -3` in place of `python3`.

   ```sh
   python3 build.py --stock-os "/path/to/stock-1.2.1/os.ldr" --out "/path/to/OPXY-Shaper-OTT"
   ```

4. Re-enter MTP file transfer. Copy the contents of the generated **`candidate`** directory to the device at these paths. Merge the folders and leave the other device files in place.

   | From `candidate` | On the OP–XY |
   | --- | --- |
   | `os.ldr` | `/os.ldr` |
   | `content/op1_factory.json` | `/content/op1_factory.json` |
   | `content/display/ott_filter.svg` | `/content/display/ott_filter.svg` |

5. Exit MTP with **Track 2**, then select **Track 5** to write the OS to the boot partition. Leave the OP–XY powered until it says **firmware written ok!**, then power-cycle. For recovery or MTP troubleshooting, follow the pinned Open-XY guide. [Open-XY installation and recovery instructions](https://github.com/etcetc000/open-xy/blob/1059d7ae510f6615bb988b99433f5817a9c36d83/docs/build.md#5-install)

## Use

- On an instrument track’s **Envelope** page, press **M2** to open Shaper. **M2** cycles through Bands, Settings and Envelope. In Four Bands, click encoders 1–4 on Bands to select Low, Low Mid, High Mid or High. All four controls follow that band.
- On Shaper **Settings**, click **encoder 1** to switch to OTT. In OTT, press **M2** for Options and click **encoder 1** to return to Shaper. Click the **white encoder** on Shaper Settings or on OTT to toggle the insert. Both sets of controls are saved per track. Filled boxes at upper right show which tracks have inserts enabled.
- **Shaper** has Punch and independent Attack, Body and Sustain shaping, Full Band and Four Bands, and Mix, Delta and isolated stage monitoring. Settings’ encoder 2 switches between the main controls and timing. Encoder 3 opens band options.
- **Track OTT** has stereo, Mid, Side and Mono focus, Drum, Pad and Mix characters, and Level Match. Its complementary first-order crossover follows OTT Send and Master FX’s lean split. Mix and Pad use OTT Send’s eight-frame detector update for Stereo and Mono, including with Level Match active. Drum and Mid/Side retain the finer detector path. The crossover and detector update can change the sound of existing Track OTT settings.

## Status

This is an experimental prerelease. The combined build passes host tests and native firmware rebuild verification. This exact package has yet to be run on an OP–XY, and on-device CPU cost is unmeasured. Earlier development builds running two Shapers alongside Mix Press showed audio dropouts in Body mode and a lockup in Sustain mode. The current Shaper includes the silent-crossover-tail fix. Its effect on those hardware issues is unverified.

## Source and credits

The build uses pinned [Open-XY](https://github.com/etcetc000/open-xy/tree/1059d7ae510f6615bb988b99433f5817a9c36d83) and [Master FX](https://github.com/pluto777111/master-fx/tree/f8c96cd23de3a78823c66396f7aaa8c083f10c66). Track OTT uses its OTT Send fixed-point port of David Braun’s `co.xfer_ott` from the Faust Libraries. Shaper is inspired by the behavior of LHI Audio’s ST4B and uses a two-sample stereo-linked detector with peak novelty, Teager–Kaiser energy and curvature. This is an unofficial community project, not affiliated with or endorsed by teenage engineering, LHI Audio or Xfer Records (makers of OTT).

If you try it, please report what happened, good or bad, in [Issues](https://github.com/pluto777111/shaper-ott-opxy/issues): your settings, how many inserts were enabled, and any dropouts or lockups.

## Licence

MIT. See [LICENSE](LICENSE). The Track OTT compressor derives from David Braun's MIT-licensed `co.xfer_ott` in the Faust Libraries. The software comes with no warranty; installing custom firmware is at your own risk.
