# GUI repair walkthrough

This evidence records safe Windows desktop interactions performed with deterministic simulation fixtures. The screenshots in this directory are captures of the running Tk/ttkbootstrap application, not mockups. Simulated device and firmware states are fixture data.

## Launch

Command: uv run --locked --offline --no-sync --extra gui -- python -m diskos_installer gui --dry-run

Direct dry-run startup opened the simulation selector with simulation mode active, no readiness probe, and no pending production operation. No Disc, USB, network, elevation, production state, or real write was used.

## Fixture journeys

| Scenario | Observed result |
| --- | --- |
| Install Sorane successfully | Install simulation complete |
| Update Sorane successfully | Update simulation complete |
| Restore stock firmware successfully | Restore simulation complete |
| Disc not connected | No Disc was found |
| Unsupported firmware | This firmware is not supported |
| Firmware file is damaged | Firmware verification failed |
| Installer tool is missing | A required installer tool is unavailable |
| Recovery backup is invalid | The saved backup cannot be restored |
| Disc disconnects before writing | The Disc disconnected before writing |
| Write result is unknown | Fixture stopped at an unknown write outcome; simulation recovery state remained distinct from real recovery lock |
| Cancelled before writing | Simulation cancelled before writing |

All 11 deterministic scenarios were selected and completed; repeated scenario selection was exercised. Simulation remained active and the real recovery lock remained false.

## Navigation and layout

- Walked Welcome, Connect, Readiness, Action, Preparation, Review, Progress, completion/error, and simulated recovery routes with fixtures.
- Settings → Diagnostics → Settings → return to the originating installer route was exercised in production-safe UI navigation and in simulation. Utility pages did not replace the current page with late readiness results.
- Theme changes between Light, Dark, and Follow System were applied repeatedly on the same active route, including Settings and expanded logs.
- Resized active windows through 800 × 600, 1024 × 768, and 1280 × 800. Footer actions stayed mapped and within the window. Advanced Options and expanded Details were viewed at 800 × 600.
- Closed the application from Welcome, Preparation, Review, and a utility page; each close completed without Tk callback exceptions.
- Clear Installer Data was viewed through preparation and review only. The destructive maintenance operation was not dispatched.

## Fail-closed source review

Source inspection confirmed that simulation dispatch accepts only the simulation sentinel for the currently selected fixture; production callables are rejected by both reviewed-operation dispatch and launch while simulation is active. Simulation entry clears pending production/review state, firmware tickets and production selections, invalidates/cancels production workers before presenting the simulation selector, and prevents stale production results from taking over utility routes. Sensitive firmware paths are revalidated after returning to preparation. These are source-level findings, not proof from a real device operation.

## Not performed

No unit or integration tests were added or run. No actual USB probe, network request, elevation, driver setup, firmware acquisition, host-data removal, installation, restore, device write, or physical recovery was performed. Physical-device safety and hardware acceptance remain owner checks. The TUI and firmware UI were not changed.
