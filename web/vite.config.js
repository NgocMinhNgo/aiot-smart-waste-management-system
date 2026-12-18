import react from '@vitejs/plugin-react';
import { defineConfig } from 'vitest/config';

// `npm run dev` serves the page on :5173 and forwards /api to the backend.
const backend = process.env.BACKEND_URL || 'http://127.0.0.1:3000';

export default defineConfig({
  plugins: [react()],
  server: { proxy: { '/api': backend } },
  test: { environment: 'jsdom', restoreMocks: true },
});
