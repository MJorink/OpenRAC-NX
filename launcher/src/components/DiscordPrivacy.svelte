<script lang="ts">
  // The profile's privacy changes at the hub as soon as the player asks, independently of Save.
  import { onMount } from "svelte";

  import { api, errorText, onProfileVisibility, type ProfileVisibility } from "$lib/api";

  let visibility = $state<ProfileVisibility>();
  let busy = $state(false);
  let error = $state("");

  onMount(() => {
    const stop = onProfileVisibility((value) => {
      visibility = value;
      error = "";
    }).catch(() => {
      visibility = "unknown";
    });

    return () => {
      void stop.then((off) => off?.());
    };
  });

  async function appearOnline() {
    busy = true;
    error = "";

    try {
      await api.appearOnline();
    } catch (e) {
      error = errorText(e);
    } finally {
      busy = false;
    }
  }
</script>

{#if visibility && visibility !== "visible" && visibility !== "guest"}
  <div class="setting" role="status">
    <span class="text">
      {#if visibility === "invisible"}
        <small>Discord sharing is paused while you're invisible to OpenRAC friends.</small>
      {:else if visibility === "locked"}
        <small>Discord sharing is paused until you unlock your profile in Multiplayer.</small>
      {:else}
        <small>Discord sharing is paused until the hub confirms your privacy setting.</small>
      {/if}
      {#if error}<small class="err">{error}</small>{/if}
    </span>
    {#if visibility === "invisible"}
      <button disabled={busy} onclick={() => void appearOnline()}>
        {#if busy}<span class="spinner"></span>{/if}Appear online
      </button>
    {/if}
  </div>
{/if}

<style>
  .setting small.err {
    color: var(--err);
  }
</style>
