# Stem spike: multi-instance sync and CPU (#71)

Question: can the AudioGraph of #27 render a channel group as a second libopenmpt instance of the
same file, with the other channels muted, and sum the instances?

**Answer: keep the design, but change how a stem is created and how it is removed.** Summing is
exact. Seeking only the new stem to the master position is not, nor is muting or unmuting channels
of a running master to hand them over. Both handovers need instances built by replaying the song's
whole history.

Method: `tests/stem_spike_tests.cpp` (libopenmpt only, no `src/` code; `--song` runs the parts that
need `MODCONDUCTOR_TEST_SONG`) and `tests/bench/stem_bench.cpp`. Numbers are from one local run:
libopenmpt 0.8.11, Release build, desktop x86-64 with an 8-core CPU, 48 kHz float stereo,
1024-frame blocks. The test song is the 18-channel XM; the generated modules are 8- and 4-channel MODs
and small IT files built by the test. Differences are in full-scale units (1.0 = full scale).

All instances use the same settings: `seek.sync_samples=1`, repeat count -1, default render
parameters.

## Identity

Two instances of one file, read with the same block sizes, are **bit-identical** (max difference 0)
for 60 s, after `set_position_seconds` on both, and across the loop point. This holds for the MOD
and for the song. The test song ends in silence, so the audible loop-point case is the generated
MOD's.

A different block size (128, 500 or 16384 frames against 1024; the player reads 128-frame
sub-blocks) gives identical output on the MOD and differs by at most about 2e-6 on the song. The
tests assert max <= 5e-6.

## Partition

Sum of the group instances against one unmuted instance, worst case over: from the start, after two
seeks, and across the loop point.

| groups | MOD max | MOD RMS | song max | song RMS |
|---|---|---|---|---|
| 2 | 3.0e-8 | 4.9e-10 | 1.3e-6 | 7.4e-8 |
| 3 | 3.0e-8 | 4.5e-10 | 1.3e-6 | 7.5e-8 |
| 7 | 3.0e-8 | 7.1e-10 | 2.7e-6 | 1.1e-7 |

The reference RMS is about 0.09 (MOD) and 0.23 (song), so the error is more than 120 dB down. The
tests assert max <= 2e-5 and RMS <= 2e-6. #27's 60 dB null criterion has a large margin.

Global effects on muted channels are still honoured (the MOD sets its speed from one channel). IT
NNA background voices partition the same way (max 1.2e-7 with 2 and 7 groups, 3.6e-7 with 3 groups
after an order/row seek). They follow their parent channel's mute mid-song: with all channels muted
the peak is 0, and with half of them muted the output is identical to an instance that had that
half muted from the start.

## Adding a stem mid-song

The reference is a stem of the same group that has played from the start.

**(a) Only the new stem seeks** to `master_pos` plus a lead of two buffers, and is compared from the
position the seek lands on. Not exact. `set_position_seconds` rounds up to the next row (15.040 s
asked, 15.200 s landed), and notes already sounding and effect memory are only approximated.

| song position | differs by more than 1e-3 for | max difference |
|---|---|---|
| 5 s | 8.4 s | 0.27 |
| 15 s | 11.2 s | 0.47 |
| 40 s | 11.8 s | 0.54 |
| 90 s | 3.4 s | 0.10 |

(MOD at 5 s: 0.7 s, max 0.07.)

**(b) Every instance seeks to the same position together.** The stem sum matches a single instance
that did the same seek (max 1.3e-6), so it is exact between instances. But the master itself then
differs from uninterrupted playback by up to 2.1 (max), for more than 20 s in places: an audible
jump.

**(c) Replay** (not in the issue, found during the spike). Build the stem, repeat on it every call
that changed the master's playback since song load (seeks, mute changes), each after the same
number of rendered frames, and discard the audio. This is **bit-identical** to a stem that played
from the start, even when the replay uses 16384-frame blocks. The master is not touched.

### A seek does not reset everything

The whole history is needed. An extra, earlier seek and 2 s of playback change what a later seek
sounds like: on a generated MOD with random notes and vibrato, a replay of only the last seek
differs from the used instance by up to 0.25 (audible for 0.4 s), while a replay of the full
history is bit-identical. Other modules tried during review differed for several seconds.

Many cases do come out clean: the 8-channel MOD and the test song are bit-identical between a used
and a fresh instance after the same seek, by time (`set_position_seconds`) and by order and row
(`set_position_order_row`). That must not be relied on. A further exception is IT with NNA
"continue": after an order/row seek the old background voices are not cut at once, and a used and a
fresh instance differ for about 30 ms (max 0.28). Instances with the same history still sum to the
single instance across such a seek.

## Muted channels do not keep their state

After muting channels with `set_channel_mute_status` and unmuting them one second later, the output
differs from a never-muted instance for up to 10 s (song, max 0.67; MOD 1 s, max 0.32). Notes that
were sounding do not resume in the right place; new notes are correct. A replay that leaves out
these mute changes therefore differs from the running instance in the same way (song max 0.46 for
10 s), so mute changes belong to the history.

`set_channel_volume(0)` and back is bit-identical, but it cannot replace the mute: an IT `Mxx`
command overwrites the channel volume, and the silenced channel plays again (peak 0.43).

Consequences:

- An instance that is muted for good (a stem outside its range, or a master built with the
  stem-owned channels muted from the start) is unaffected.
- Handing a range back to the master by unmuting it is **not** exact.
- User mute and unmute already behave like this in the single-instance player. It is not a stem
  problem.

## Installing a stem

The obvious handover mutes the range in the running master in the buffer the stem is first mixed.
It is not exact: libopenmpt ramps the newly muted voices out over about 5 to 10 ms while the stem
already plays them at full level. The other way is to swap in a master that was built by replay
with the range muted from the start, at the same buffer boundary. Difference from a single
instance, stem of the lower half of the channels:

| where | mute flip: max | differs by more than 1e-3 for | master swap: max |
|---|---|---|---|
| song, 5 s | 0.24 | 8 ms | 1.1e-6 |
| song, 15 s | 0.34 | 3 ms | 9.9e-7 |
| MOD, 5 s | 0.12 | 2.9 s | 1.5e-8 |

The flip is not wrong everywhere (at 40 s into the song it was clean), but it cannot be relied on.

## Random state

`get_ctls()` offers no seed or random setting. Two instances of the same bytes, in one process:

| feature | result |
|---|---|
| IT instrument random volume variation | differ |
| IT instrument random panning variation | differ |
| IT random vibrato waveform (`S33`) | differ |
| IT random panbrello waveform (`S53`) | differ |
| IT sample auto-vibrato, random waveform | differ |
| IT without any of these | bit-identical |
| MOD vibrato waveform 3 (`E43`) | bit-identical |
| the test song | bit-identical |

The differences change from run to run and were between 0.2 and 0.8 (max). XM and S3M random
features were not tested.

While instances only play, this does no harm: each channel is heard from exactly one instance, so
nothing doubles or cancels, and random variation does not change timing. It does matter at a
handover. A replayed stem or master is a new instance with a new random take, so when a stem is
installed or removed, notes already sounding can switch volume, pan or vibrato in one step. With
these features replay is not exact, a step or click at install and removal cannot be excluded, and
this covers every channel of a replaced master, not only the stem's. A null test against a dry
render cannot hold either, and two renders of the same file (for example play and export) do not
match, even with one instance.

## CPU and memory

Time per 1024-frame block (the buffer lasts 21 333 us), 7500 blocks, including the sum. Test song,
18 channels, channels split evenly between master and stems:

| instances | median us | p99 us | max us |
|---|---|---|---|
| master only | 26 | 35 | 51 |
| master + 1 stem | 33 | 41 | 49 |
| master + 3 stems | 45 | 56 | 72 |
| master + 7 stems | 73 | 91 | 128 |
| one instance, all channels muted | 5 | 7 | 10 |

Generated 8-channel MOD: 17/20, 22/27, 34/39 and 60/70 us (median/p99) for 0, 1, 3 and 7 stems.

- Memory: about 1.4 MB of heap per instance for the 30 KiB test song (1.3 MB for the generated
  MOD). Each instance has its own copy of the sample data, so large modules cost more.
- Building an instance takes about 8 ms; a seek under 1 ms.
- Replay, strategy (c), per minute of audio already played: 72 ms with all channels (a replacement
  master plays nearly all of them), 30 ms with a quarter of the channels (a small stem), 15 ms
  fully muted. It counts from song load, not from the last seek. After 5 minutes a replacement
  master takes 0.36 s and a small stem 0.15 s; after an hour of looped playback, about 4.3 s and
  1.8 s.

## Recommendation for #27

**Keep** one instance per effected group, summed with the master. Nothing found rules it out. Adjust
the following.

1. **Create a stem by replay (c), not by seeking to `master_pos`, and replace the master with it.**
   Keep a history of every call that changes the master's playback since song load, each with the
   number of frames rendered before it: user seeks, the player's own `set_position_order_row`
   calls (loop restore, end of song), repeat-count changes and user mute changes. The audio thread
   publishes these into a bounded queue; a worker keeps the log. To add a stem, the worker builds
   the stem and a replacement master (the range muted from the start), replays the log into both
   until they are within a buffer or two, and at install the audio thread discards the rest
   (bounded), swaps the master and starts mixing the stem in one buffer. Events that arrive while
   building are replayed too; a song swap drops the build. Do not flip the mute of the running
   master.
2. **Seek all instances together** when the user seeks. With the same history that is exact.
3. **Remove a stem the same way:** build a replacement master by replaying the same log, without
   the removed range in its ownership mute, and swap it in at one buffer boundary while retiring
   the stem. Until it is ready, keep the stem and clear its processor (dry). Removal is not
   immediate: about 72 ms of work per minute played (0.36 s after 5 minutes, 4.3 s after an hour),
   and adding a stem costs this plus the stem's own replay. Do not unmute the running master, and
   do not use channel volume for ownership.
4. **Keep every instance and read it every buffer**, also when its whole group is user-muted. A
   muted instance costs about 5 us; one that stops reading falls out of step.
5. **CPU budget:** all instances together, without effects, stay under 10 % of the buffer period
   (2.1 ms at 1024 frames). Here 7 stems use under 0.5 %, leaving room for slower machines and the
   effect chains of #28. No stem limit is needed for the instances themselves; memory is the thing
   to watch for large modules.
6. **Null tests use modules without random features.** Document that IT random variation gives a
   different take per instance, so installing or removing a stem may audibly change notes that are
   sounding.

### Changes this implies in #27's body

- "Aligning a new stem": replace the five steps (seek to `master_pos + lead`, read back `T'`,
  install at `T'`, flip the ownership mutes) with point 1. The plan's AudioGraph bullet ("a new stem
  starts at `set_position_seconds(master_pos)`") changes the same way.
- "Removing a stem": replace "unmute the range in the master" with point 3. `player.cpp` changes then
  also include swapping the master instance, on add as well as on remove.
- New: the playback history log of point 1. The last seek alone is not enough.
- Acceptance "added mid-song keeps that null result from the install buffer on (no offset, no
  click) ... the same holds after it is removed": reachable with points 1 and 3 for modules without
  random features. For modules with them neither the null result nor "no click" can be promised.
- Mute/solo tests compare against a dry render with the **same mute history since song load**.
  Replayed instances then match it, including the stale state after an unmute.
- A dry reference must also have the same seek history. With IT NNA, instances with different
  histories differ for about 30 ms after `seek_order`; `seek_seconds` was exact.
- Add the CPU budget of point 5, the replay latency of point 3, and the random-feature limitation of
  point 6 (also for the NNA manual check and export comparisons).
- Not tested: replay across a song end with repeat count 0.
