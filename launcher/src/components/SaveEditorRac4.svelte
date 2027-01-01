<script lang="ts">
  // Deadlocked's campaign slots, including split-screen and party saves. The card commands
  // validate the draft against the original file (docs/RAC4_SAVE_FORMAT.md).
  import SaveEditorDialog from "$components/SaveEditorDialog.svelte";
  import SaveNumber from "$components/SaveNumber.svelte";
  import SkillPointGrid from "$components/SkillPointGrid.svelte";
  import { api } from "$lib/api";
  import {
    alphaMods,
    changedRac4,
    fieldErrorsRac4,
    fitAlpha,
    levelUp,
    maxAmmo,
    medalLimits,
    medals,
    nanotech,
    omegaMods,
    skins,
    tabsRac4,
  } from "$lib/saveEditRac4";

  let {
    serial,
    slot,
    playing = false,
    party = false,
    onclose,
  }: {
    serial: string;
    slot: number;
    playing?: boolean;
    party?: boolean;
    onclose: (changedCard: boolean) => void;
  } = $props();

  let place = $state(0);
  let item = $state(0);
  const difficulty = [
    "No record",
    "Couch Potato",
    "Contestant",
    "Gladiator",
    "Hero",
    "Exterminator",
  ];
  const switches = [
    ["subtitles", "Subtitles"],
    ["stereo", "Stereo sound"],
    ["widescreen", "Widescreen"],
    ["helpText", "Help text"],
  ] as const;
</script>

<SaveEditorDialog
  {slot}
  {playing}
  {party}
  {onclose}
  tabs={tabsRac4}
  validate={fieldErrorsRac4}
  changed={changedRac4}
  readSlot={() => api.readSaveRac4(serial, slot, party)}
  writeSlot={(fingerprint, fields) =>
    api.writeSaveRac4(serial, slot, party, fingerprint, $state.snapshot(fields))}
  restore={(backup, fingerprint) => api.undoSaveRac4(serial, slot, party, fingerprint, backup)}
>
  {#snippet children(view, fields, errors, current)}
    {#if current === "ratchet"}
      {const health = $derived(nanotech(view, fields.xp))}
      {const goal = $derived(view.thresholds[health - 9])}
      <section>
        <h3>
          Ratchet <span class="count">
            {view.coop || party ? "Co-op" : "Solo"} · {view.challenge
              ? `Challenge Mode ${String(view.challenge)}`
              : "Campaign"}
          </span>
        </h3>
        <SaveNumber
          label="Bolts"
          bind:value={fields.bolts}
          max={view.maxBolts}
          error={errors.bolts}
        />
        <SaveNumber
          label="Dread Points"
          action=""
          bind:value={fields.dreadPoints}
          max={2147483647}
          error={errors.dreadPoints}
        />
        <SaveNumber
          label="XP"
          bind:value={fields.xp}
          max={view.thresholds.at(-1) ?? 0}
          error={errors.xp}
        />
        <div class="line">
          <span>Max nanotech</span>
          <div class="field">
            <strong>{health}</strong>
            {#if goal !== undefined && !errors.xp}
              <button class="ghost small" onclick={() => (fields.xp = goal)}>Level up</button>
              <span class="dim">{goal.toLocaleString()} XP for {health + 1}</span>
            {/if}
          </div>
        </div>
        <h3>Medals</h3>
        <div class="grid">
          {#each medals as name, i (name)}
            {#if medalLimits[i]}
              <label class="pair">
                {name}
                <input
                  type="number"
                  min="0"
                  step="1"
                  max={medalLimits[i]}
                  bind:value={fields.medals[i]}
                  aria-invalid={!!errors[`medal${String(i)}`]}
                />
              </label>
            {/if}
          {/each}
        </div>
      </section>
    {:else if current === "weapons"}
      {const inv = $derived(fields.inventory)}
      {const gun = $derived(inv.weapons[item])}
      {const info = $derived(view.weapons[item])}
      {const cap = $derived(view.challenge ? 99 : 10)}
      <section>
        <h3>
          Weapons
          <select aria-label="Weapon" bind:value={item}>
            {#each view.weapons as w, i (w.name)}
              <option value={i}>
                {w.name} · {inv.weapons[i]?.level
                  ? `V${String(inv.weapons[i]?.level)}`
                  : "Not owned"}
              </option>
            {/each}
          </select>
        </h3>
        {#if info && gun}
          <div class="line">
            <span>Level</span>
            <div class="field">
              <strong>{gun.level === 0 ? "Not owned" : gun.level}</strong>
              <button
                class="ghost small"
                disabled={gun.level >= cap}
                onclick={() => {
                  levelUp(gun, info, view.challenge);
                }}
              >
                {gun.level ? "Level up" : "Get weapon"}
              </button>
              <button
                class="ghost small"
                disabled={gun.level >= cap}
                onclick={() => {
                  for (let i = gun.level; i < cap; i++) levelUp(gun, info, view.challenge);
                }}
              >
                Max level
              </button>
              {#if gun.level && gun.level === view.fields.inventory.weapons[item]?.level}
                <span class="dim">{info.xp.toLocaleString()} XP</span>
              {/if}
            </div>
          </div>
          {#if gun.level}
            <SaveNumber
              label="Ammo"
              action="Max ammo"
              bind:value={gun.ammo}
              max={maxAmmo(gun, info)}
              error={errors[`ammo${String(item)}`]}
            />
            <div class="line">
              <label for="omega">Omega Mod</label>
              <div class="field">
                <select id="omega" bind:value={gun.omega}>
                  <option value={0}>None</option>
                  {#each info.omega as mod (mod)}
                    <option value={mod} disabled={!inv.unlocked[mod - 1]}>{omegaMods[mod]}</option>
                  {/each}
                </select>
              </div>
            </div>
            <h3>
              Alpha Mods
              <span class="count">
                {Math.min(10, gun.level)}
                {gun.level === 1 ? "slot" : "slots"}
              </span>
            </h3>
            <div class="grid">
              {#each gun.alpha.slice(0, gun.level) as mod, i (i)}
                <label class="pair">
                  Slot {i + 1}
                  <select
                    value={mod}
                    disabled={mod > 0 && inv.spares[mod - 1] === 255}
                    onchange={(e) => {
                      fitAlpha(fields, gun, info, i, Number(e.currentTarget.value));
                    }}
                  >
                    <option value={0}>Empty</option>
                    {#each info.alpha as id (id)}
                      <option value={id} disabled={id !== mod && !inv.spares[id - 1]}>
                        {alphaMods[id]}
                      </option>
                    {/each}
                  </select>
                </label>
              {/each}
            </div>
          {/if}
        {/if}
        <h3>Spare Alpha Mods</h3>
        <p class="note">
          Add spares here to fit them to a weapon. Removing an Ammo Mod can lower your ammo.
          {#if inv.spares.includes(255)}
            Make room in your spares before removing a mod you have 255 of.
          {/if}
        </p>
        <div class="grid">
          {#each alphaMods.slice(1) as name, i (i)}
            <label class="pair">
              {name}<input
                type="number"
                min="0"
                max="255"
                step="1"
                bind:value={inv.spares[i]}
                aria-invalid={!!errors[`spare${String(i)}`]}
              />
            </label>
          {/each}
        </div>
        <h3>Unlocked Omega Mods</h3>
        <div class="grid">
          {#each omegaMods.slice(1) as name, i (i)}
            <label>
              <input
                type="checkbox"
                bind:checked={inv.unlocked[i]}
                disabled={inv.weapons.some((w) => w.omega === i + 1)}
              />{name}
            </label>
          {/each}
        </div>
        {#if errors.omega}<p class="err-text">{errors.omega}</p>{/if}
      </section>
    {:else if current === "skins"}
      <section>
        <h3>Skins</h3>
        {#each fields.wearing.slice(0, view.coop ? 2 : 1) as wearing, i (i)}
          <div class="line">
            <label for={`skin-${String(i)}`}>Player {i + 1}</label>
            <div class="field">
              <select id={`skin-${String(i)}`} bind:value={fields.wearing[i]}>
                {#each skins as skin, k (skin)}
                  <option value={k} disabled={k > 0 && !fields.skins[k - 1] && wearing !== k}>
                    {skin}
                  </option>
                {/each}
              </select>
            </div>
          </div>
        {/each}
        <h3>
          Unlocked skins <button class="ghost small" onclick={() => fields.skins.fill(true)}>
            All
          </button>
        </h3>
        <div class="grid">
          {#each fields.skins as unlocked, i (i)}
            <label>
              <input
                type="checkbox"
                bind:checked={fields.skins[i]}
                disabled={fields.wearing.includes(i + 1) && unlocked}
              />{skins[i + 1]}
            </label>
          {/each}
        </div>
      </section>
    {:else if current === "missions" || current === "skills"}
      {const planet = $derived(fields.planets[place])}
      {const info = $derived(view.planets[place])}
      {const was = $derived(view.fields.planets[place])}
      <section>
        <h3>
          {current === "missions" ? "Missions" : "Skill points"}
          <select aria-label="Planet" bind:value={place}>
            {#each view.planets as p, i (p.id)}
              <option value={i}>{p.name}</option>
            {/each}
          </select>
        </h3>
        {#if planet && info && was}
          {#if current === "skills"}
            <div class="field">
              <span class="count">
                {planet.skills.filter(Boolean).length} of {planet.skills.length}
              </span>
              <button class="ghost small" onclick={() => planet.skills.fill(true)}>All</button>
              <button class="ghost small" onclick={() => planet.skills.fill(false)}>None</button>
            </div>
            <SkillPointGrid
              bind:on={planet.skills}
              was={was.skills}
              points={info.skills.map((name) => ({ name }))}
            />
          {:else}
            <p class="note">
              Zero wins marks a mission unfinished. Your best difficulty carries over into Challenge
              Mode. Changing wins won’t give you rewards or play story scenes.
            </p>
            <table>
              <thead><tr><th>Mission</th><th>Wins</th><th>Best difficulty</th></tr></thead>
              <tbody>
                {#each info.missions as m, i (m.number)}
                  {const title = $derived(
                    info.missions.some(
                      (other) => other.name === m.name && other.number !== m.number,
                    )
                      ? `${m.name} ${String(i + 1)}`
                      : m.name,
                  )}
                  <tr>
                    <td>{title}</td>
                    <td>
                      <input
                        type="number"
                        min="0"
                        max="255"
                        step="1"
                        aria-label={`${title} wins`}
                        aria-invalid={!!errors[`wins${String(place)}-${String(i)}`]}
                        bind:value={planet.wins[i]}
                        oninput={(e) => {
                          if (!e.currentTarget.valueAsNumber) planet.best[i] = was.best[i] ?? 0;
                        }}
                      />
                    </td>
                    <td>
                      <select
                        aria-label={`${title} best difficulty`}
                        bind:value={planet.best[i]}
                        disabled={!planet.wins[i]}
                      >
                        {#each difficulty as name, k (name)}
                          <option value={k} disabled={k < (was.best[i] ?? 0)}>{name}</option>
                        {/each}
                      </select>
                    </td>
                  </tr>
                {/each}
              </tbody>
            </table>
          {/if}
        {/if}
      </section>
    {:else}
      <section>
        <h3>Game options</h3>
        {#each switches as [key, label] (key)}
          <div class="line">
            <label for={key}>{label}</label>
            <div class="field">
              <input type="checkbox" id={key} bind:checked={fields.options[key]} />
            </div>
          </div>
        {/each}
        <h3>Volume</h3>
        {#each ["Music", "Effects", "Dialogue"] as name, i (name)}
          <div class="line">
            <label for={name}>{name}</label>
            <div class="field">
              <input
                id={name}
                type="range"
                min="0"
                max="1024"
                step="1"
                bind:value={fields.options.volumes[i]}
              />
              {Math.round(((fields.options.volumes[i] ?? 0) * 100) / 1024)}%
            </div>
          </div>
        {/each}
      </section>
    {/if}
  {/snippet}
</SaveEditorDialog>

<style>
  .grid {
    display: grid;
    gap: 6px 20px;
    grid-template-columns: repeat(auto-fit, minmax(min(100%, 190px), 1fr));
  }
  .grid label {
    display: flex;
    gap: 8px;
    align-items: center;
    min-height: 36px;
    font-size: 0.875rem;
  }
  .pair {
    justify-content: space-between;
  }
  .grid input[type="number"] {
    width: 76px;
  }
  select {
    max-width: 100%;
    font-size: 0.875rem;
  }
  input[type="range"] {
    width: min(100%, 300px);
  }
  td select {
    width: 100%;
  }
</style>
