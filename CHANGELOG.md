# Changelog

## 0.3.2 — 2026-09-09

- Mount the microSD for the lifetime of the settings overlay before reading or writing `ui.ini` and game profiles.
- Fix the `2162-0002` crash whose reported PC resolves to the first unmounted filesystem operation.
- The language selector saves the choice and shows `Saved · press B`; the user exits through the normal B-button path and reopens TouchpadNX.
- Keep all automatic overlay lifecycle actions out of the language callback.
- Make ring capacity deduction portable across MSVC and GCC so the public host-test workflow builds on Linux.

## 0.3.1 — 2026-09-09

- Fixed the `2162-0002` nx-ovlloader crash triggered by changing the interface language.
- After saving a language, TouchpadNX now closes normally to Ultrahand; reopening it applies the selected language.
- Removed same-overlay self-chainloading, which is not safe with the tested nx-ovlloader version.

## 0.3.0 — 2026-09-09

- Added complete English and Russian translations for the settings overlay and built-in guide.
- English is now the default language.
- Added a `Language / Язык` selector that saves the choice and immediately reloads TouchpadNX.
- Store the interface language in `config/TouchpadNX/ui.ini`, independently of game profiles.

## 0.2.2 — 2026-09-09

- Добавлена встроенная страница «Как пользоваться», доступная из верхней части меню.
- В справке описаны быстрый старт, различия Trackpad и Virtual Stick, кнопки, отображение зоны и профили.
- Указано текущее поведение HUD: открытие Ultrahand закрывает зону, после чего её можно снова запустить из TouchpadNX.
- Зафиксирована успешная проверка отображения HUD 0.2.1 на целевой Switch OLED.

## 0.2.1 — 2026-09-09

- Исправлено чтение комбинации запуска из `config/ultrahand/config.ini`; по умолчанию используется `ZL + ZR + ↓`.
- HUD теперь рисуется в полноширинной полосе с двумя буферами по схеме устойчивых игровых мониторов.
- Фокус ввода возвращается игре после подготовки первого кадра HUD.
- Если обычная комбинация оверлея не сработает, удержание `L + R + −` выключает тачпад и автоматически закрывает HUD.
- При плотности 0% пункт запуска HUD больше не открывает невидимый оверлей.

## 0.2.0 — 2026-09-09

- Add an optional persistent in-game HUD matching the configured touch zone.
- Render a filled rounded rectangle with density from 0% to 100% and eight selectable colors.
- Keep game input in the foreground while the HUD is active; the normal Ultrahand combo closes the HUD and returns to the overlay menu.
- Use one zone-sized RGBA4444 framebuffer, submit at 10 Hz, and redraw pixels only when visible state or appearance changes.
- Advance the configuration protocol to version 3 and migrate saved version 2 profiles with default HUD settings.

## 0.1.2 — 2026-09-09

- Smooth repeated integer touchscreen coordinates instead of centering the right stick between one-pixel movements.
- Apply acceleration after velocity filtering so coordinate spikes are not amplified first.
- Change default smoothing from 8 ms to 24 ms and acceleration from 0.40 to 0.20.
- Reset old version 1 profiles by advancing the configuration protocol to version 2.
- Preserve immediate centering on finger lift; stationary input expires within 40 ms.

## 0.1.1 — 2026-09-09

- Fixed the boot-time `0xE001 (InvalidPriority)` abort seen twice on Switch OLED with HOS 22.5.0 and Atmosphère 1.11.2.
- Pass libstratosphere's user priority 16 when creating the worker thread; it converts this to the intended Horizon priority 44.
- Record the first hardware result and retain the experimental status until the corrected build is tested.

## 0.1.0 — 2026-09-09

- Initial experimental build. Do not install its sysmodule: it aborts during boot.
