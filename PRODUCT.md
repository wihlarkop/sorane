# Product

<!-- impeccable:product-schema 1 -->

## Platform

adaptive

## Users

FiiO SNOWSKY DISC owners, especially first-time and non-technical users who want to install or update Sorane, restore stock firmware, or understand what to do when a check fails.

## Product Purpose

Sorane Installer guides a user through installing and updating Sorane on the FiiO SNOWSKY DISC, restoring verified stock firmware, and using recovery guidance when an operation has an uncertain result. Success means the user understands the next safe action and the installer only reports outcomes the shared engine has verified.

## Positioning

A single Python installer engine powers the desktop GUI, keyboard-driven TUI, non-interactive CLI, and isolated offline simulator. It keeps firmware validation, backup, restore, confirmation, and recovery behavior authoritative across frontends.

## Operating Context

The installer runs on a host computer while the Disc is connected by USB in its supported recovery mode. Users may instead explore deterministic dry-run fixtures offline, without a Disc, USB access, network, elevation, firmware files, or production-state changes. Automation continues to use the existing CLI and compatibility paths.

## Capabilities and Constraints

- Install and update Sorane from a supported official FiiO firmware archive.
- Restore stock firmware from a verified local backup or supported official archive.
- Inspect host and device readiness, firmware compatibility, backup integrity, progress, completion, and recovery states.
- Preserve existing destructive-operation confirmations, atomic verified backups, firmware base gates, and unknown-write recovery behavior.
- GUI uses ttkbootstrap; TUI uses Textual; both reuse the existing service workflows.
- TUI interactions must work with the keyboard alone in terminals as small as 80 by 24 columns and rows.
- GUI supports resizing, Windows DPI scaling, Light, Dark, and Follow System.
- The legacy non-interactive CLI, package names, protocols, and compatibility paths remain supported.

## Brand Commitments

Use the product name Sorane Installer and retain the phrase “Powered by diskOS”. Preserve the existing Sorane charcoal, sage, and lime identity. Keep upstream diskOS attribution and GPL obligations.

## Evidence on Hand

The current repository contains the Python installer service and safety-critical adapters, CLI compatibility entry points, ttkbootstrap theme tokens, Textual frontend, deterministic fixture scenarios, and approved GUI/TUI reference artwork. Physical-device and native release acceptance are not implied by these artifacts.

## Product Principles

- Guide first-time users through one safe decision at a time.
- Explain technical terms before asking the user to act on them.
- Reuse one authoritative installer workflow across every interface.
- Keep simulation visibly and technically isolated from device operations.
- Never claim success or recovery status without evidence from the installer engine.

## Accessibility & Inclusion

Provide plain-language guidance, readable contrast, predictable focus and keyboard navigation. The TUI must not depend on mouse input or hide primary controls at 80 by 24. The GUI must accommodate resizing and Windows DPI scaling.
