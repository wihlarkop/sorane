# Desktop GUI Direction

## Product intent

The desktop installer should give a first-time user one clear next step. It uses the Open Sky idea of a clear way forward through quiet typography, open space, and restrained blue accents. The visual system is distinct from the inherited diskOS dashboard. Sorane Installer remains the primary brand, with “Powered by diskOS” visible in the application header.

## Structure

- Keep one persistent application shell with a slim progress header, small utility links, one central page host, and a predictable footer.
- Show exactly one workflow page in the page host. When a route changes, destroy the old page widgets before rendering the new page.
- Follow Welcome → Connect → Readiness → Action → Preparation → Review → Operation → Finish. Each task has its own preparation and review.
- Keep Settings, Diagnostics, and Dry Run available from the header, outside the primary task sequence.
- Keep workflow state in the application service and page state, separately from disposable Tk widgets. Theme changes redraw the active route, including progress and results.

## Visual tokens

`diskos_installer/gui_theme.py` owns the shared palette and typography. Light uses cool off-white and white surfaces with slate text. Dark uses deep slate and charcoal. Both use restrained blue for primary actions and focus, with distinct warning amber, error red, and success green. System typography uses Segoe UI when present on Windows and the desktop's resolved native font elsewhere; the log uses a readable fixed-width font.

Use a consistent heading, body, helper, and button hierarchy. Keep flat surfaces for the workflow, use spacing before borders, and wrap long user-facing text. Logs live under a collapsible Details control with a dark/light-aware text palette and scrolling.

## Safety and simulation

Readiness checking is an explicit step. Review explains the selected task and source before the existing destructive confirmation. Progress keeps the user informed about connection safety. Completion states whether the device changed and whether it is safe to disconnect. Unknown write outcomes keep the recovery wait instructions visible and prevent unsafe navigation or close.

Dry Run stays inside the same guided pages. It uses deterministic simulation fixtures and displays a persistent no-device-access badge. Simulation services do not construct production adapters or access USB, network, elevation, production state, or device writes. A fixture result always identifies its scenario and next step.

## Implementation boundary

`diskos_installer/gui_experience.py` owns the desktop page lifecycle and workflow presentation. It reuses the existing `App` service callbacks, installation backend, firmware validation, and recovery gates from `diskos_installer/gui.py`. `diskos_installer/gui.py` continues to provide the legacy module and command compatibility path. The Textual frontend and firmware/UI payloads are outside this GUI redesign.
