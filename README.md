# Track Inserts for OP–XY

On up to four instrument tracks, choose **Shaper**, **Track OTT**, or **Gate**, with independent bypass and settings saved with the project. The insert runs after the instrument filter, before fader and sends.

## Build the standalone package

You need Git, Python 3.11 or newer, and your own stock OP–XY OS **1.2.1** `os.ldr`. Clone this package and the pinned Open-XY **0.0.8** SDK into sibling directories. Store your stock image and build output outside the checkouts.

```sh
git clone https://github.com/pluto777111/shaper-ott-opxy.git
git clone https://github.com/etcetc000/open-xy.git
cd open-xy
git switch --detach 234a769bc985f2af1344799e4b6874141d20b373
git apply ../shaper-ott-opxy/standalone/open-xy-0.0.8-press-and-inserts.patch
python3 sdk.py toolchain fetch
```

On Apple silicon, extract `lib/gcc/bfin-elf/8.0.0/libgcc.a` from the pinned Windows toolchain archive and copy that one file to the same relative path under `open-xy/local/toolchain/`. The patch verifies the archive member against Open-XY's Windows profile before using it for Blackfin arithmetic. The Windows toolchain already has this file. [Pinned Open-XY Windows toolchain archive](https://github.com/etcetc000/open-xy/releases/download/toolchain-1/open-xy-toolchain-windows-x86_64.zip)

```sh
python3 sdk.py build --extension ../shaper-ott-opxy/track_inserts --stock-os /path/to/stock/os.ldr --profiling off --out /path/to/new-build
```

Use the Open-XY guide to install the entire generated `candidate/` folder and keep a copy of the stock image for recovery. The native build reproduced the firmware byte for byte from a fresh source compilation on Apple silicon. Device testing of this standalone package and Windows validation are pending. [Open-XY build and installation guide](https://github.com/etcetc000/open-xy/blob/234a769bc985f2af1344799e4b6874141d20b373/docs/build.md)

### Build Press and Track Inserts together

Clone [`master-fx`](https://github.com/pluto777111/master-fx) beside the other checkouts. Both repositories carry the same SDK patch. Apply it once in a fresh Open-XY checkout and select both extensions in the build command.

```sh
python3 sdk.py build --extension ../shaper-ott-opxy/track_inserts --extension ../master-fx/master_press --stock-os /path/to/stock/os.ldr --profiling off --out /path/to/new-combined-build
```

Press and Track Inserts passed native rebuild verification separately and together. Each registers its own audio and control hooks. The SDK reports conflicts when selected extensions require the same stock hook.

## Controls

- Press **M2** from an instrument track's **Envelope** page to open the insert. Press **M2** again to cycle its pages.
- **Shift + click encoder 3** cycles Shaper → OTT → Gate. **Shift + click encoder 4** toggles bypass.
- Gate's first page covers pattern, step count and step edit, rate, length, swing, envelope and depth. Its second page covers filter, phaser, pan and output.

## Earlier Shaper + Track OTT prerelease

The earlier release has its own automatic builder and control mapping. [Prerelease source and README](https://github.com/pluto777111/shaper-ott-opxy/releases)

## Source and credits

The earlier prerelease uses pinned [Open-XY](https://github.com/etcetc000/open-xy/tree/1059d7ae510f6615bb988b99433f5817a9c36d83) and [Master FX](https://github.com/pluto777111/master-fx/tree/f8c96cd23de3a78823c66396f7aaa8c083f10c66). Track OTT uses its OTT Send fixed-point port of David Braun’s `co.xfer_ott` from the Faust Libraries. Shaper is inspired by the behavior of LHI Audio’s ST4B and uses a two-sample stereo-linked detector with peak novelty, Teager–Kaiser energy and curvature. This is an unofficial community project, not affiliated with or endorsed by teenage engineering, LHI Audio or Xfer Records (makers of OTT).

If you try it, please report what happened, good or bad, in [Issues](https://github.com/pluto777111/shaper-ott-opxy/issues): your settings, how many inserts were enabled, and any dropouts or lockups.

## Licence

MIT. See [LICENSE](LICENSE). The Track OTT compressor derives from David Braun's MIT-licensed `co.xfer_ott` in the Faust Libraries. The software comes with no warranty; installing custom firmware is at your own risk.

The SDK patch includes Open-XY code under the [Open-XY MIT license](LICENSE-OPEN-XY).
