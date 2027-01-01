<script lang="ts">
  const id = $props.id();
  // A whole-number row in the save editors, with a shortcut to the highest value.
  let {
    label,
    value = $bindable(),
    max,
    error,
    action = "Max",
  }: {
    label: string;
    value: number;
    max: number;
    error?: string;
    action?: string;
  } = $props();
</script>

<div class="line">
  <label for={id}>{label}</label>
  <div class="field">
    <input {id} type="number" min="0" {max} step="1" bind:value aria-invalid={!!error} />
    {#if action}
      <button class="ghost small" onclick={() => (value = max)} disabled={value === max}>
        {action}
      </button>
    {/if}
    {#if error}<span class="err-text">{error}</span>{/if}
  </div>
</div>
