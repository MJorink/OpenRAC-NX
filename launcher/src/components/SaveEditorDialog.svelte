<script module lang="ts">
  interface SlotView {
    planetName: string | null;
    savedAt: string | null;
    playSeconds: number;
    fingerprint: string;
    fields: object;
  }
</script>

<script lang="ts" generics="V extends SlotView">
  // The shared save dialog owns the draft and the backup. Each editor supplies its tabs,
  // validation, fields and card commands.
  import { onMount, type Snippet } from "svelte";

  import Icon from "$components/Icon.svelte";
  import SaveEditorNav from "$components/SaveEditorNav.svelte";
  import type { SaveBackupInfo } from "$lib/api";
  import { toast } from "$lib/app.svelte";
  import { inertPage, portal } from "$lib/portal";
  import { slotSubtitle, slotTitle } from "$lib/saveEdit";

  interface Part {
    key: string;
    label: string;
    detail?: string;
    edited: boolean;
  }
  type Errors = Record<string, string>;
  let {
    slot,
    playing,
    onclose,
    party = false,
    readSlot,
    writeSlot,
    restore,
    validate,
    changed,
    tabs,
    children,
  }: {
    slot: number;
    playing: boolean;
    onclose: (changedCard: boolean) => void;
    party?: boolean;
    readSlot: () => Promise<V>;
    writeSlot: (
      fingerprint: string,
      fields: V["fields"],
    ) => Promise<{ view: V; backup: SaveBackupInfo }>;
    restore: (backup: string, fingerprint: string) => Promise<unknown>;
    validate: (view: V, fields: V["fields"]) => Errors;
    changed: (view: V, fields: V["fields"]) => boolean;
    tabs: (view: V, fields: V["fields"]) => Part[];
    children: Snippet<[V, V["fields"], Errors, string]>;
  } = $props();

  let view = $state.raw<V | null>(null);
  let fields = $state<V["fields"] | null>(null);
  let loadError = $state<string | null>(null);
  let saveError = $state<string | null>(null);
  let busy = $state(false);
  let saved = $state<SaveBackupInfo | null>(null);
  let touchedCard = false;
  let modalEl = $state<HTMLElement | null>(null);

  const errors = $derived(view && fields ? validate(view, fields) : {});
  const dirty = $derived(!!view && !!fields && changed(view, fields));
  const canSave = $derived(dirty && !busy && !playing && Object.keys(errors).length === 0);

  async function load() {
    loadError = null;

    try {
      const read = await readSlot();

      view = read;
      fields = structuredClone(read.fields);
    } catch (e) {
      loadError = String(e);
    }
  }

  async function save() {
    if (!view || !fields || !canSave) return;
    busy = true;
    saveError = null;

    try {
      const result = await writeSlot(view.fingerprint, fields);

      view = result.view;
      fields = structuredClone(result.view.fields);
      saved = result.backup;
      touchedCard = true;
    } catch (e) {
      saveError = String(e);
    } finally {
      busy = false;
    }
  }

  async function undo() {
    if (!saved || !view || playing || busy) return;
    busy = true;
    saveError = null;

    try {
      await restore(saved.name, view.fingerprint);
      toast(`Slot ${String(slot + 1)} is back as it was before the edit.`, "info");
      onclose(true);
    } catch (e) {
      saveError = String(e);
    } finally {
      busy = false;
    }
  }

  function close() {
    if (busy) return;
    onclose(touchedCard);
  }

  let current = $state("ratchet");
  let bodyEl = $state<HTMLElement | null>(null);

  /** A part opens at its top. */
  function top() {
    bodyEl?.scrollTo(0, 0);
  }

  const parts = $derived(view && fields ? tabs(view, fields) : []);

  function reset() {
    if (view) fields = structuredClone(view.fields);
  }

  onMount(() => {
    const back = document.activeElement instanceof HTMLElement ? document.activeElement : null;
    const release = inertPage();

    modalEl?.focus();
    void load();

    return () => {
      release();
      back?.focus();
    };
  });
</script>

<svelte:window
  onkeydown={(e) => {
    if (e.key === "Escape") close();
    else if ((e.ctrlKey || e.metaKey) && e.key.toLowerCase() === "s") {
      e.preventDefault();
      if (canSave) void save();
    }
  }}
/>

<div class="overlay" role="presentation" {@attach portal}>
  <button class="backdrop" onclick={close} tabindex="-1" aria-label="Close the save editor"
  ></button>
  <div
    class="modal rise"
    role="dialog"
    aria-modal="true"
    aria-labelledby="save-editor-title"
    tabindex="-1"
    bind:this={modalEl}
  >
    <div class="head">
      <div class="grow">
        <h2 id="save-editor-title">
          {party ? "Party · " : ""}{view
            ? slotTitle(slot, view.planetName)
            : `Slot ${String(slot + 1)}`}
        </h2>
        {#if view && slotSubtitle(view.savedAt, view.playSeconds)}
          <p class="sub">{slotSubtitle(view.savedAt, view.playSeconds)}</p>
        {/if}
      </div>
    </div>

    <div class="frame" inert={busy}>
      {#if view && fields && !loadError}
        <SaveEditorNav {parts} bind:current panel="save-editor-body" onopen={top} />
      {/if}
      <div
        class="body"
        id="save-editor-body"
        role={view && fields ? "tabpanel" : undefined}
        bind:this={bodyEl}
      >
        {#if loadError}
          <p class="problem"><Icon name="warn" size={16} />{loadError}</p>
        {:else if !view || !fields}
          <p class="muted row"><span class="spinner"></span>Reading the save…</p>
        {:else}
          {@render children(view, fields, errors, current)}
        {/if}
      </div>
    </div>

    <div class="foot">
      {#if saveError}
        <p class="problem"><Icon name="warn" size={16} />{saveError}</p>
      {/if}
      {#if saved && !dirty}
        <div class="row">
          <span class="grow ok">
            <Icon name="save" size={16} />Saved. Undo restores your backup.
          </span>
          <button class="ghost" onclick={undo} disabled={busy || playing}>Undo</button>
          <button
            onclick={() => {
              onclose(true);
            }}
            disabled={busy}
          >
            Close
          </button>
        </div>
      {:else}
        <div class="row">
          <span class="grow dim">Your memory card is backed up before anything is written.</span>
          {#if dirty}
            <button class="ghost" onclick={reset} disabled={busy}>Reset</button>
          {/if}
          <button class="ghost" onclick={close} disabled={busy}>
            {dirty ? "Cancel" : "Close"}
          </button>
          <button
            class="primary"
            onclick={save}
            disabled={!canSave}
            title={playing ? "Close the game first" : "Save (Ctrl+S)"}
          >
            {#if busy}<span class="spinner"></span>{:else}<Icon name="save" size={16} />{/if}Save
          </button>
        </div>
      {/if}
    </div>
  </div>
</div>

<style>
  .overlay {
    position: fixed;
    inset: 0;
    z-index: 100;
    display: flex;
    align-items: center;
    justify-content: center;
    padding: 24px;
  }

  .backdrop {
    position: absolute;
    inset: 0;
    width: 100%;
    height: 100%;
    border: none;
    border-radius: 0;
    padding: 0;
    background: color-mix(in srgb, var(--ink-deep) 75%, transparent);
    backdrop-filter: blur(4px);
    cursor: default;
  }

  .modal {
    position: relative;
    z-index: 1;
    width: 100%;
    max-width: 980px;
    height: calc(100vh - 48px);
    background: var(--card);
    --control: var(--control-card);
    --control-hi: var(--control-card-hi);
    border-radius: var(--radius);
    box-shadow: var(--shadow);
    display: flex;
    flex-direction: column;
    overflow: hidden;
  }

  .modal:focus {
    outline: none;
  }

  .head,
  .foot {
    padding: 16px 22px;
    background: var(--card-hi);
  }

  .head {
    display: flex;
    align-items: flex-start;
    gap: 12px;
    border-bottom: 1px solid var(--line);
  }

  .head h2 {
    margin: 0;
    overflow-wrap: anywhere;
  }

  .sub {
    margin: 4px 0 0;
    font-size: 0.8125rem;
    color: var(--soft);
  }

  /* A short window keeps its height for the save itself. */
  @media (max-height: 640px) {
    .overlay {
      padding: 12px;
    }

    .modal {
      height: calc(100vh - 24px);
    }

    .head,
    .foot {
      padding: 10px 22px;
    }
  }

  /* The parts' tabs over the open part. */
  .frame {
    flex: 1;
    min-height: 0;
    display: flex;
    flex-direction: column;
  }

  .body {
    flex: 1;
    min-width: 0;
    min-height: 0;
    padding: 4px 22px 20px;
    overflow: auto;
  }

  .foot {
    border-top: 1px solid var(--line);
  }

  .foot .row {
    flex-wrap: wrap;
    gap: 8px;
    font-size: 0.8125rem;
  }

  .body :global {
    .note {
      margin: 8px 0;
      font-size: 0.75rem;
      color: var(--dim);
    }

    .line {
      display: grid;
      grid-template-columns: minmax(0, 120px) minmax(0, 1fr);
      align-items: center;
      gap: 12px;
      padding: 10px 0;
      border-top: 1px solid var(--line);
    }

    .line:last-child {
      border-bottom: 1px solid var(--line);
    }

    .line label {
      min-width: 90px;
    }

    .field {
      display: flex;
      align-items: center;
      gap: 10px;
      flex-wrap: wrap;
    }

    table {
      width: 100%;
      border-collapse: collapse;
      font-size: 0.875rem;
    }

    th,
    td {
      text-align: left;
      height: 40px;
      padding: 0 12px 0 0;
      border-bottom: 1px solid var(--line);
    }

    th {
      height: 28px;
      font-size: 0.75rem;
      font-weight: 400;
      color: var(--dim);
    }

    input[type="number"] {
      font: inherit;
      font-size: 0.875rem;
      font-variant-numeric: tabular-nums;
      width: 130px;
      background: var(--control);
      color: var(--text);
      border-radius: var(--radius-sm);
      padding: 6px 10px;
    }

    input[type="number"][aria-invalid="true"] {
      box-shadow: inset 0 0 0 2px var(--err);
    }

    td input[type="number"] {
      width: 80px;
    }

    .dim {
      color: var(--soft);
    }

    .err-text {
      color: var(--err);
      font-size: 0.8125rem;
    }

    /* Room between the page's parts, as Going Commando's editor has. */
    section h3 {
      display: flex;
      flex-wrap: wrap;
      align-items: center;
      gap: 10px;
      margin: 14px 0 8px;
    }

    .count {
      font-size: 0.8125rem;
      font-weight: 500;
      color: var(--soft);
    }
  }

  .foot .dim {
    color: var(--soft);
  }

  .problem {
    display: flex;
    gap: 8px;
    align-items: center;
    color: var(--err);
  }
</style>
