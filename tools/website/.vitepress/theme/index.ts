import { h } from 'vue';
import DefaultTheme from 'vitepress/theme';
import HomeBanner from './HomeBanner.vue';
import LatestRelease from './LatestRelease.vue';
import './style.css';

export default {
  extends: DefaultTheme,
  Layout: () => h(DefaultTheme.Layout, null, { 'home-hero-before': () => h(HomeBanner) }),
  enhanceApp({ app }) {
    app.component('LatestRelease', LatestRelease);
  },
};
