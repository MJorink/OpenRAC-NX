<script lang="ts">
  // Up Your Arsenal's save fields (docs/RAC3_SAVE_FORMAT.md).
  import Icon from "$components/Icon.svelte";
  import SaveEditorDialog from "$components/SaveEditorDialog.svelte";
  import SaveNumber from "$components/SaveNumber.svelte";
  import SkillPointGrid from "$components/SkillPointGrid.svelte";
  import { api, type Rac3SaveFields, type Rac3SaveView } from "$lib/api";
  import { changedRac3, fieldErrorsRac3, setAllTitanium, titaniumCount } from "$lib/saveEditRac3";

  let {
    serial,
    slot,
    playing = false,
    onclose,
  }: {
    serial: string;
    slot: number;
    /** The launcher is running the game, which writes the card too: saving waits until it is closed. */
    playing?: boolean;
    /** `true` when the card changed (saved or undone), so the list reads it again. */
    onclose: (changedCard: boolean) => void;
  } = $props();

  /** The editor's parts, one open at a time. */
  type Part = "ratchet" | "weapons" | "titanium" | "skills";

  function tabs(view: Rac3SaveView, fields: Rac3SaveFields) {
    const was = view.fields;
    const now = fields;
    const differs = (a: unknown, b: unknown) => JSON.stringify(a) !== JSON.stringify(b);
    const count = ([a, b]: [number, number]) => `${String(a)}/${String(b)}`;
    const list: { key: Part; label: string; detail?: string; edited: boolean }[] = [
      { key: "ratchet", label: "Ratchet", edited: now.bolts !== was.bolts },
      {
        key: "weapons",
        label: "Weapons",
        detail: count([now.weapons.filter((w) => w.owned).length, now.weapons.length]),
        edited: differs(now.weapons, was.weapons),
      },
      {
        key: "titanium",
        label: "Titanium bolts",
        detail: count(titaniumCount(view, now)),
        edited: differs(now.planets, was.planets),
      },
      {
        key: "skills",
        label: "Skill points",
        detail: count([now.skillPoints.filter(Boolean).length, now.skillPoints.length]),
        edited: differs(now.skillPoints, was.skillPoints),
      },
    ];

    return list;
  }
</script>

<SaveEditorDialog
  {slot}
  {playing}
  {onclose}
  {tabs}
  validate={fieldErrorsRac3}
  changed={changedRac3}
  readSlot={() => api.readSaveRac3(serial, slot)}
  writeSlot={(fingerprint, fields) =>
    api.writeSaveRac3(serial, slot, fingerprint, $state.snapshot(fields))}
  restore={(backup) => api.restoreBackup(serial, backup)}
>
  {#snippet children(view, fields, errors, current)}
    {#if current === "ratchet"}
      <section aria-labelledby="se3-ratchet-h">
        <h3 id="se3-ratchet-h">Ratchet</h3>
        <SaveNumber
          label="Bolts"
          bind:value={fields.bolts}
          max={view.maxBolts}
          error={errors.bolts}
        />
      </section>
    {:else if current === "weapons"}
      <section aria-labelledby="se3-weapons-h">
        <h3 id="se3-weapons-h">
          Weapons <span class="count">
            {fields.weapons.filter((w) => w.owned).length} of {fields.weapons.length}
          </span>
        </h3>
        <p class="note">
          Owning a weapon and its version are shown as the save has them. The ammo of an owned
          weapon can be changed, up to its version's full ammo.
        </p>
        <table>
          <thead>
            <tr><th>Weapon</th><th>Version</th><th>Ammo</th></tr>
          </thead>
          <tbody>
            {#each fields.weapons as state, i (state.id)}
              {const w = $derived(
                view.weapons[i] ?? {
                  id: state.id,
                  name: "",
                  versionName: "",
                  version: 1,
                  maxAmmo: 0,
                  xp: 0,
                },
              )}
              <tr class={{ dim: !state.owned }}>
                <td>{w.name}</td>
                <td>{state.owned ? w.versionName : "Not owned"}</td>
                <td>
                  {#if state.owned && w.maxAmmo > 0}
                    <input
                      type="number"
                      min="0"
                      max={w.maxAmmo}
                      step="1"
                      aria-label={`${w.name} ammo`}
                      bind:value={state.ammo}
                      aria-invalid={!!errors[`ammo-${String(w.id)}`]}
                    />
                    <span class="dim"> / {w.maxAmmo}</span>
                    <button
                      class="ghost small"
                      onclick={() => {
                        state.ammo = w.maxAmmo;
                      }}
                      disabled={state.ammo === w.maxAmmo}
                    >
                      Fill
                    </button>
                  {:else}
                    <span class="dim">–</span>
                  {/if}
                </td>
              </tr>
            {/each}
          </tbody>
        </table>
      </section>
    {:else if current === "titanium"}
      <section aria-labelledby="se3-planets-h">
        <h3 id="se3-planets-h">
          Titanium bolts <span class="count">
            {titaniumCount(view, fields)[0]} of {titaniumCount(view, fields)[1]}
          </span>
          <span class="grow"></span>
          <button
            class="ghost small"
            onclick={() => {
              setAllTitanium(view, fields, true);
            }}
          >
            All
          </button>
          <button
            class="ghost small"
            onclick={() => {
              setAllTitanium(view, fields, false);
            }}
          >
            None
          </button>
        </h3>
        <div class="planets">
          {#each fields.planets as state, i (state.id)}
            {const p = $derived(view.planets[i])}
            {#if p}
              {const found = $derived(p.titaniumPlaces.filter((k) => state.titanium[k]).length)}
              <div class={["planet", { full: found === p.titaniumPlaces.length }]}>
                <span class="planet-name" title={p.name}>{p.name}</span>
                <div class="bolts" role="group" aria-label={`Titanium bolts on ${p.name}`}>
                  {#each p.titaniumPlaces as k, n (k)}
                    <button
                      class={[
                        "tbolt",
                        {
                          on: state.titanium[k],
                          edited: state.titanium[k] !== view.fields.planets[i]?.titanium[k],
                        },
                      ]}
                      aria-pressed={state.titanium[k]}
                      aria-label={`Titanium bolt ${String(n + 1)} on ${p.name}`}
                      onclick={() => (state.titanium[k] = !state.titanium[k])}
                    >
                      <Icon name="bolt" size={14} />
                    </button>
                  {/each}
                </div>
                <span class="planet-count">{found}/{p.titaniumPlaces.length}</span>
              </div>
            {/if}
          {/each}
        </div>
        {#if errors.titanium}<p class="err-text">{errors.titanium}</p>{/if}
        <p class="note">
          Each planet shows only the titanium bolts it has. {view.titaniumSpent} spent on skins.
        </p>
      </section>
    {:else}
      <section aria-labelledby="se3-skills-h">
        <h3 id="se3-skills-h">
          Skill points <span class="count">
            {fields.skillPoints.filter(Boolean).length} of {fields.skillPoints.length}
          </span>
          <span class="grow"></span>
          <button
            class="ghost small"
            onclick={() => {
              fields.skillPoints = fields.skillPoints.map(() => true);
            }}
          >
            All
          </button>
          <button
            class="ghost small"
            onclick={() => {
              fields.skillPoints = fields.skillPoints.map(() => false);
            }}
          >
            None
          </button>
        </h3>
        <SkillPointGrid
          bind:on={fields.skillPoints}
          was={view.fields.skillPoints}
          points={view.skillPoints}
        />
      </section>
    {/if}
  {/snippet}
</SaveEditorDialog>

<style>
  .planets {
    display: grid;
    margin-bottom: 8px;
  }

  /* One planet per row: name, its bolts, how many are found. */
  .planet {
    display: grid;
    grid-template-columns: 160px 1fr auto;
    align-items: center;
    gap: 12px;
    height: 40px;
    border-bottom: 1px solid var(--line);
  }

  .planet-name {
    min-width: 0;
    font-size: 0.8125rem;
    font-weight: 600;
    overflow: hidden;
    text-overflow: ellipsis;
    white-space: nowrap;
  }

  .planet-count {
    min-width: 28px;
    text-align: right;
    font-size: 0.75rem;
    color: var(--soft);
    font-variant-numeric: tabular-nums;
  }

  .planet.full .planet-count {
    color: var(--amber);
  }

  .bolts {
    display: flex;
    flex-wrap: wrap;
    gap: 4px;
  }

  .tbolt {
    position: relative;
    padding: 0;
    width: 26px;
    height: 26px;
    min-height: 0;
    justify-content: center;
    color: var(--dim);
    background: var(--control);
  }

  .tbolt.on {
    color: var(--bar-ink-deep);
    background: var(--gold);
    box-shadow: none;
  }

  /* A changed bolt: the editors' amber dot, in the corner. */
  .tbolt.edited::after {
    content: "";
    position: absolute;
    top: -3px;
    right: -3px;
    width: 8px;
    height: 8px;
    border-radius: 50%;
    background: var(--amber);
    box-shadow: 0 0 0 2px var(--panel);
  }
</style>
