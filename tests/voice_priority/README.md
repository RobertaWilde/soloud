# Voice priority checks

Run:

```sh
tests/voice_priority/run_checks.sh
```

The test uses an instrumented audio source to verify that the voices chosen
for mixing match the voices SoLoud reports as active. It covers:

- higher priority values are retained before lower values;
- equal priorities use volume and then trigger order;
- live priority changes cause the active set to be recalculated;
- protected voices remain active even when their priority is lower;
- the hard `VOICE_COUNT` limit rejects an equal-priority new voice and lets
  a higher-priority voice replace the lowest-priority newest voice.

`AudioSource::setPriority()` sets the default for new instances.
`Soloud::setPriority()` / `setVoicePriority()` changes a live voice.
Higher numeric values mean higher priority. The default is zero.
