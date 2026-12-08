<script setup lang="ts">
import { useData } from 'vitepress';

const { theme } = useData();
const release = theme.value.release as { tag: string; date: string; url: string } | null;
</script>

<template>
  <p v-if="release" class="lw-release">
    Latest release: <a :href="release.url">{{ release.tag }}</a> from {{ release.date }}.
    Struck-out files are not in it yet.
  </p>
</template>
