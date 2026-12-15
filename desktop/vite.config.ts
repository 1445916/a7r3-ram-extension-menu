import { defineConfig } from "vite";
import react from "@vitejs/plugin-react";

// Tauri expects the dev server on a fixed port and serves the frontend
// from a custom protocol in production builds.
export default defineConfig({
  plugins: [react()],
  clearScreen: false,
  server: {
    port: 5173,
    strictPort: true,
    host: "127.0.0.1",
    watch: {
      // Prevent chokidar from dying on the locked Rust build artifacts.
      ignored: ["**/src-tauri/target/**", "**/node_modules/**"],
    },
  },
  envPrefix: ["VITE_", "TAURI_"],
  build: {
    target: "es2022",
    outDir: "dist",
  },
});
