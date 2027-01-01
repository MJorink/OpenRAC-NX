# pipeline_seed

Keeps the pipeline seed: the Vulkan pipeline keys of the project's own runs, built in so that a
first run makes them ahead (`pipeline-seed` in docs/port/RENDER_PERF.md).

The seed is `port/polaris/backends/vulkan/pipelines/pipeline_seed.jsonl`, one key a line. It names
programs and modes as the shader compiler does. Each build matches it to its own shaders with
`programs.tsv`, the shader compiler's list of programs. So it stays right when a shader changes.

A Vulkan run saves its keys beside its pipeline cache, as `vulkan_pipelines_*.bin.manifest` in the
cache folder. Add them with the `programs.tsv` of the build that made the run:

```sh
# From the top of OpenRAC.
SEED=port/polaris/backends/vulkan/pipelines/pipeline_seed.jsonl
PROGRAMS=port/build/release/generated/shader_package/programs.tsv
python3 port/tools/pipeline_seed/seed.py merge $SEED $PROGRAMS RUN.manifest...
python3 port/tools/pipeline_seed/seed.py check $SEED $PROGRAMS
python3 -m unittest discover -s port/tools/pipeline_seed -v   # its tests
```

- The effects, the 2D and the world's mixes need no run: `ways_of` in `seed.py` lists every way.
- Add runs after new passes or new modes. Play each level with an empty cache folder and use
  every weapon.
- Record with `OPENRAC_RENDER_OPT_OFF=vk-pipeline-library` too. Such a run saves the cull and depth
  state that Android, macOS and iOS bake into a pipeline (`fixed` in the seed).
- Keep the default anti-aliasing (4x) in Classic. The game puts the player's own in its place.
- A run of one device serves the others. The build gives a key to the same program without material
  pages too, and in Classic to every choice of its recipe.
- An HDR run adds nothing: the game makes the HDR keys from the plain ones.
- When `check` names a program, a recipe was renamed, removed or added beside it. Change the name in
  the seed, or remove its lines.
