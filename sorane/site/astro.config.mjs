import { defineConfig } from 'astro/config';
import starlight from '@astrojs/starlight';
import sitemap from '@astrojs/sitemap';

export default defineConfig({
  site: 'https://sorane.wihlarkop.com',
  integrations: [
    starlight({
      title: 'Sorane',
      favicon: '/favicon.svg',
      description:
        'Open-source firmware and Open Sky UI for the FiiO Snowsky Disc, built on discfw.',
      head: [
        {
          tag: 'meta',
          attrs: {
            property: 'og:image',
            content: 'https://sorane.wihlarkop.com/img/og-sorane.svg',
          },
        },
        {
          tag: 'meta',
          attrs: {
            name: 'twitter:card',
            content: 'summary_large_image',
          },
        },
      ],
      social: [
        {
          icon: 'github',
          label: 'GitHub',
          href: 'https://github.com/wihlarkop/sorane',
        },
      ],
      customCss: ['./src/styles/opensky.css'],
      components: {
        ThemeSelect: './src/components/ThemeToggle.astro',
      },
      sidebar: [
        {
          label: 'Sorane (Firmware)',
          items: [
            { label: 'Overview & Highlights', slug: 'overview' },
            { label: 'Features', slug: 'features' },
            { label: 'Install & Migrate', slug: 'install-and-restore' },
            { label: 'Updates & Recovery', slug: 'updates-and-recovery' },
            { label: 'Changelog / Release Notes', slug: 'release-notes' },
            { label: 'Audio, EQ & DAC', slug: 'audio-and-eq' },
            { label: 'Themes & Screensavers', slug: 'themes' },
            { label: 'Web Remote & Lyric Studio', slug: 'web-remote' },
            { label: 'Interactive Web Demo', slug: 'demo-guide' },
            { label: 'Showcase & Capture Guide', slug: 'showcase-guide' },
            { label: 'FAQ & Licenses', slug: 'faq-and-licenses' },
          ],
        },
        {
          label: 'Sorane Studio (Desktop App)',
          items: [
            { label: 'Overview & Download', slug: 'studio/overview' },
            { label: 'Flash, Update & Backup', slug: 'studio/flash-and-backup' },
            { label: 'Studio Tools & Settings', slug: 'studio/tools-and-settings' },
          ],
        },
      ],
    }),
    sitemap(),
  ],
});
