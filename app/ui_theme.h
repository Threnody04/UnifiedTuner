#pragma once
// Presentation only: no device operations, services, power setters or driver addresses.
#include <map>
#include <string>
#include <cwchar>
#include <commctrl.h>
#include <dwmapi.h>

/*
    Design tokens
    -------------
    One place for the whole visual language. Every control, card and painting
    routine reads these instead of inventing colours locally, so the surface
    stays consistent when something is restyled.

    Cool dark surfaces, mint primary actions and warm fault indicators.
*/
static const COLORREF kUiBackground = RGB(12, 18, 26);
static const COLORREF kUiCard = RGB(22, 31, 43);
static const COLORREF kUiCardInset = RGB(14, 22, 32);
static const COLORREF kUiBorder = RGB(69, 90, 111);
static const COLORREF kUiBorderSoft = RGB(42, 57, 74);
static const COLORREF kUiText = RGB(240, 245, 251);
static const COLORREF kUiTextDim = RGB(187, 202, 219);
static const COLORREF kUiTextMuted = RGB(144, 164, 185);
static const COLORREF kUiAccent = RGB(90, 229, 200);
static const COLORREF kUiSuccess = RGB(87, 228, 181);
static const COLORREF kUiWarning = RGB(255, 199, 108);
static const COLORREF kUiDanger = RGB(255, 135, 136);
static const COLORREF kUiAccentText = RGB(7, 32, 34);

/* RoundRect takes the diameter of the corner ellipse in logical pixels. */
static const int kUiRadiusCard   = 22;
static const int kUiRadiusButton = 14;

/* Single source of truth for the UI language: 0 = English, 1 = Russian,
   2 = Simplified Chinese. g_uiLanguage is the only stored state; the helpers
   keep call sites readable without three variables that could drift apart. */
static int g_uiLanguage=0;
static bool UiIsRussian(){return g_uiLanguage==1;}
static bool UiIsChinese(){return g_uiLanguage==2;}
static int g_uiDpi=96;
static HFONT g_uiFont=nullptr, g_uiHeadingFont=nullptr, g_uiStateFont=nullptr;
static HFONT g_uiMetricFont=nullptr, g_uiCaptionFont=nullptr, g_uiMonoFont=nullptr;
static HBRUSH g_uiBackground=nullptr, g_uiCard=nullptr, g_uiCardInset=nullptr, g_uiStateBrush=nullptr;
static HWND g_title=nullptr, g_subtitle=nullptr, g_label=nullptr, g_hint=nullptr;
static HWND g_details=nullptr, g_note=nullptr, g_footer=nullptr, g_language=nullptr;
static std::map<HWND,std::wstring> g_uiText;
static HWND g_summaryLabel[3]{},g_summaryValue[3]{},g_summaryHint[3]{};
static COLORREF g_uiStateColor=kUiAccent;

/* Card + state-pill geometry is registered during layout and consumed by paint,
   so the drawn frames can never drift away from the control positions. */
struct UiCardRect { int x,y,w,h; bool inset; HWND field=nullptr; };
static UiCardRect g_uiCards[16]; static int g_uiCardCount=0;
static UiCardRect g_uiStatePill{0,0,0,0};

struct UiBtnState { bool hot=false; bool pressed=false; };
static std::map<HWND,UiBtnState> g_uiButtons;
/* GDI has no alpha, so translucent-looking surfaces are pre-computed. */
static COLORREF UiBlend(COLORREF fg,COLORREF bg,int percentFg) {
    int r=(GetRValue(fg)*percentFg+GetRValue(bg)*(100-percentFg))/100;
    int g=(GetGValue(fg)*percentFg+GetGValue(bg)*(100-percentFg))/100;
    int b=(GetBValue(fg)*percentFg+GetBValue(bg)*(100-percentFg))/100;
    return RGB(r,g,b);
}
static void UiSetStateColor(COLORREF c) {
    g_uiStateColor=c;
    if(g_uiStateBrush){DeleteObject(g_uiStateBrush);g_uiStateBrush=nullptr;}
    g_uiStateBrush=CreateSolidBrush(UiBlend(c,kUiCardInset,20));
}

static const COLORREF g_uiAccentFill=kUiAccent;
static const COLORREF g_uiAccentForeground=kUiAccentText;

struct UiTranslation { const wchar_t* en; const wchar_t* ru; };
static const UiTranslation kUiTranslations[] = {
    { L"Recovery needs verification", L"Проверьте восстановление" },
    { L"Recovery unverified after a memory fault.", L"Восстановление не подтверждено." },
    { L"Recovery unverified.", L"Восстановление не подтверждено." },
    { L"Rollback verified.", L"Откат подтверждён." },
    { L"Rollback failed / ", L"Сбой отката / " },
    { L"Last apply", L"Применение" },
    { L"Last restore", L"Восстановление" },
    { L"Read fault", L"Ошибка чтения" },
    { L"Power settings only affect the selected GPU. Experimental limits require independent validation.", L"Экспериментальные лимиты требуют проверки на вашем устройстве." },
    { L"Available controls", L"Доступно" },
    { L"RTX tuning", L"Настройка RTX" },
    { L"Verify the selected limit before applying.", L"Проверьте лимит перед применением." },
    { L"Current policy limit", L"Текущий лимит" },
    { L"Factory power limit", L"Заводской лимит" },
    { L"Pending selection", L"До применения" },
    { L"Readback from driver", L"Показания драйвера" },
    { L"Experimental targets require validation on your device.", L"Проверьте экспериментальные лимиты." },
    { L"System diagnostics", L"Диагностика" },
    { L"Restart helper", L"Перезапуск службы" },
    { L"Driver help", L"Справка" },
    { L"Restart GPU", L"Перезапуск GPU" },
    { L"Tuning controls", L"Настройки" },
    { L"Power service offline", L"Служба недоступна" },
    { L"4.1 Unified Tuner  /  TGP + Core/Memory + XBAR/MSVDD + GPC:XBAR", L"4.1 Unified Tuner  /  TGP + Core/Memory + XBAR/MSVDD + GPC:XBAR" },
    { L"ADVANCED RTX TUNING", L"РАСШИРЕННЫЙ РАЗГОН RTX" },
    { L"Apply tuning", L"Применить разгон" },
    { L"Reset tuning", L"Сбросить разгон" },
    { L"Restart NVIDIA device", L"Перезапустить NVIDIA" },
    { L"Core offset", L"Смещение Core" },
    { L"Memory offset", L"Смещение памяти" },
    { L"XBAR offset", L"Смещение XBAR" },
    { L"MSVDD offset", L"Смещение MSVDD" },
    { L"NVVDD offset", L"Смещение NVVDD" },
    { L"GPC:XBAR ratio", L"Коэффициент GPC:XBAR" },
    { L"RTX 4090: 150-250 W. 4080: 150-225 W. 4060/4070: 120-150 W. 4050: 115-140 W (40-series kernel path requires its own nvlddmkm build fingerprint, otherwise UNSUPPORTED NVIDIA DRIVER; NvAPI tuning still works). RTX 5050/5060/5070: 115-140 W experimental. 5070 Ti: 145-180 W. 5080/5090: 175-250 W via Nvpwr (250 W is not load-validated); a matching XMG platform also shows a coherent 250 W 19-target entry. 275 W remains locked without a coherent contract.", L"RTX 4090: 150-250 Вт. 4080: 150-225 Вт. 4060/4070: 120-150 Вт. 4050: 115-140 Вт (ядро 40-й серии требует собственного отпечатка сборки nvlddmkm, иначе UNSUPPORTED NVIDIA DRIVER; разгон NvAPI по-прежнему работает). RTX 5050/5060/5070: экспериментальные 115-140 Вт. RTX 5070 Ti: 145-180 Вт. RTX 5080/5090: 175-250 Вт через Nvpwr (250 Вт не проверено под нагрузкой); на совместимой платформе XMG также появляется согласованная цель 250 Вт из 19 целей. 275 Вт остаётся заблокированным без согласованного контракта." },
    { L"4.1 Unified Tuner  /  Per-Monitor DPI V2 + coherent TGP + writable NvAPI tuning", L"4.1 Unified Tuner  /  Per-Monitor DPI V2 + coherent TGP + управление NvAPI" },
    { L"Restart Nvpwr driver", L"Перезапустить драйвер Nvpwr" },
    { L"Driver mode help", L"Режим драйвера" },
    { L"Tuning capability probe:", L"Проверка возможностей разгона:" },
    { L"Core offset: planned via NVIDIA-supported clock controls; runtime range must be queried.", L"Core offset: планируется через интерфейс управления частотами NVIDIA; диапазон должен определяться во время работы." },
    { L"Memory offset: planned; +5000 MHz is enabled only if the selected GPU/driver reports it.", L"Memory offset: +5000 МГц будет доступно только если выбранные GPU/драйвер реально сообщают такой диапазон." },
    { L"XBAR/MSVDD/GPC:XBAR: integration path known, but driver 616.92 must pass a read-only NvAPI layout probe first.", L"XBAR/MSVDD/GPC:XBAR: путь интеграции известен, но драйвер 616.92 сначала должен пройти read-only проверку структуры NvAPI." },
    { L"Entry13/Entry14: no standalone slider; writes are allowed only inside the validated XMG coherent 250 W transaction.", L"Entry13/Entry14: отдельного ползунка нет; запись разрешена только внутри валидированной согласованной транзакции XMG 250 Вт." },
    { L"NVVDD/MSVDD: no arbitrary overvoltage; only driver-reported offset/limit controls with readback.", L"NVVDD/MSVDD: без произвольного overvoltage; только диапазоны/смещения, сообщённые драйвером, с readback." },
    { L"The driver will verify NVIDIA policy readback and roll back on a failed transition, but it cannot guarantee hardware safety.", L"Драйвер проверит чтение политики NVIDIA и попытается вернуть исходное состояние при неудачном переходе. Это не гарантирует безопасность оборудования." },
    { L"5070 Ti: previous physical tests cover 145, 150 and 160 W only. Other targets and 5080/5090 profiles are unvalidated.", L"5070 Ti: физические тесты ранее проводились только для 145, 150 и 160 Вт. Остальные значения и профили 5080/5090 не проверены." },
    { L"EXPERIMENTAL / NOT LOAD-VALIDATED on this GPU profile. This can exceed the laptop OEM electrical and thermal design.", L"ЭКСПЕРИМЕНТАЛЬНО / НЕ ПРОВЕРЕНО ПОД НАГРУЗКОЙ на этом профиле GPU. Значение может превышать расчётные возможности питания и охлаждения ноутбука." },
    { L"140 W restores the original runtime baseline. The driver and power-control logic are unchanged.", L"140 Вт возвращает исходное состояние. Драйвер и алгоритм управления не изменены." },
    { L"If this is an unrecognized external state, reboot Windows to reconstruct stock NVIDIA policy.", L"Если внешнее состояние не распознано, перезагрузите Windows для восстановления штатной политики NVIDIA." },
    { L"This build is test-signed and requires TESTSIGNING ON with Secure Boot disabled.", L"У этой сборки тестовая подпись. Windows не разрешила загрузку. Проверьте код ошибки выше." },
    { L"This is above the factory 140 W ceiling. Monitor GPU temperature and stability.", L"Это выше заводского предела 140 Вт. Контролируйте температуру GPU и стабильность." },
    { L"No further write is attempted. Use Restore stock or reboot if status is mixed.", L"Дальнейшая запись не выполняется. При смешанном состоянии верните штатные настройки или перезагрузите Windows." },
    { L"Choose a target, then click Apply. Selecting a value alone does not apply it.", L"Выбери мощность и нажми «Применить». Сам выбор значения ничего не меняет." },
    { L"Checked next to UnifiedTuner.exe and the project dist/driver build folders.", L"Проверены папка UnifiedTuner.exe и каталоги сборки dist/driver." },
    { L" is absent. Reboot once, then run UnifiedTuner.exe as administrator.", L" отсутствует. Перезагрузите Windows и запустите UnifiedTuner.exe от имени администратора." },
    { L"UI refresh 1.5.0  /  Existing driver and control logic unchanged", L"Обновление интерфейса 1.5.0  /  Исходный драйвер и алгоритм не изменены" },
    { L"Driver service stopped while starting. Win32 service exit=", L"Служба драйвера остановилась при запуске. Код Win32=" },
    { L"Run build.ps1 again and make sure Nvpwr.sys was produced.", L"Проверьте результат сборки и наличие файла Nvpwr.sys." },
    { L"UI 1.5  •  Driver compatibility: original 1.4.1 rules", L"Интерфейс 1.5  •  Проверка совместимости: исходные правила 1.4.1" },
    { L"Could not restart stale Nvpwr driver (stop failed):", L"Не удалось остановить ранее загруженный Nvpwr:" },
    { L"Stock 140 W could not be verified after restore.", L"После восстановления не удалось подтвердить штатные 140 Вт." },
    { L"Timed out waiting for driver service state ", L"Истекло время ожидания состояния службы " },
    { L"Run UnifiedTuner.exe as administrator.", L"Запустите UnifiedTuner.exe от имени администратора." },
    { L"RTX 5070 Ti Laptop  /  NVIDIA 616.92", L"RTX 5070 Ti Laptop  /  NVIDIA 616.92" },
    { L"Normalizing to stock 140 W first...", L"Предварительный возврат к штатным 140 Вт…" },
    { L"Nvpwr service reached RUNNING but ", L"Служба Nvpwr запущена, но " },
    { L"Confirm experimental power target", L"Подтверждение выбранной мощности" },
    { L"Detecting GPU / OEM baseline...", L"Определение GPU / OEM-лимита…" },
    { L"ARMED / staging at OEM ceiling", L"ПОДГОТОВЛЕНО / промежуточный OEM-лимит" },
    { L"Preparing power transition...", L"Подготовка изменения мощности…" },
    { L"QueryServiceStatusEx failed:", L"Ошибка QueryServiceStatusEx:" },
    { L"Existing application profile", L"Профиль исходного приложения" },
    { L"Driver could not be started", L"Не удалось запустить драйвер" },
    { L"MIXED - click Restore stock", L"СМЕШАННОЕ СОСТОЯНИЕ — верните штатные настройки" },
    { L"ChangeServiceConfig failed:", L"Ошибка ChangeServiceConfig:" },
    { L"Last successful status read", L"Последнее успешное чтение" },
    { L"UNSUPPORTED NVIDIA DRIVER", L"НЕПОДДЕРЖИВАЕМЫЙ ДРАЙВЕР NVIDIA" },
    { L"Nvpwr driver is not open.", L"Соединение с драйвером Nvpwr не открыто." },
    { L"Restoring stock 140 W...", L"Возврат к штатным 140 Вт…" },
    { L"ARMED / staging at 140 W", L"ПОДГОТОВЛЕНО / промежуточные 140 Вт" },
    { L"Nvpwr.sys was not found.", L"Файл Nvpwr.sys не найден." },
    { L"Not applied by selection", L"Выбор не применяет настройку" },
    { L"Flags init/elig/amount:", L"Флаги init/elig/amount:" },
    { L"nvlddmkm.sys not found", L"nvlddmkm.sys не найден" },
    { L"PRECONDITION NOT READY", L"ИСХОДНЫЕ УСЛОВИЯ НЕ ГОТОВЫ" },
    { L"GPU context not found", L"Контекст GPU не найден" },
    { L"OpenSCManager failed:", L"Ошибка OpenSCManager:" },
    { L"CreateService failed:", L"Ошибка CreateService:" },
    { L"StartService failed (", L"Ошибка StartService (" },
    { L"Unsupported / unknown", L"Не поддерживается / не определён" },
    { L"Status query failed:", L"Ошибка запроса состояния:" },
    { L"Detected timestamp:", L"Метка времени драйвера:" },
    { L"Confirm power limit", L"Подтверждение мощности" },
    { L"OpenService failed:", L"Ошибка OpenService:" },
    { L"Status and details", L"Состояние и подробности" },
    { L"Starting driver...", L"Запуск драйвера…" },
    { L"Driver unavailable", L"Драйвер недоступен" },
    { L"Restoring stock...", L"Возврат штатных настроек…" },
    { L"Current effective:", L"Действующий лимит:" },
    { L"Set power failed (", L"Ошибка установки мощности (" },
    { L"GPU power settings", L"Настройки мощности GPU" },
    { L"Unknown NVIDIA GPU", L"GPU NVIDIA не определён" },
    { L"GPU POWER CONTROL", L"УПРАВЛЕНИЕ МОЩНОСТЬЮ GPU" },
    { L"Technical details", L"Технические сведения" },
    { L"Base / F7 input:", L"База / вход F7:" },
    { L"Restore failed (", L"Ошибка восстановления (" },
    { L"CONTEXT INVALID", L"КОНТЕКСТ НЕКОРРЕКТЕН" },
    { L"Dynamic amount:", L"Динамическая добавка:" },
    { L"Selected target", L"Выбранное значение" },
    { L"Supported KMD:", L"Поддерживаемый KMD:" },
    { L"Upper ceiling:", L"Верхняя граница:" },
    { L"MAX effective:", L"Действующий MAX:" },
    { L"NVIDIA status:", L"Статус NVIDIA:" },
    { L", driver exit=", L", код драйвера=" },
    { L"No status data", L"Нет данных о состоянии" },
    { L"Restore stock", L"Вернуть штатные" },
    { L"140 W — Stock", L"140 Вт — Штатные" },
    { L"Refreshing...", L"Обновление…" },
    { L"Predicted F7:", L"Расчётный F7:" },
    { L"Unknown error", L"Неизвестная ошибка" },
    { L"NVPWR CONTROL", L"NVPWR CONTROL" },
    { L"OEM baseline:", L"Штатный OEM-лимит:" },
    { L"Target power", L"Выбор мощности" },
    { L"Status error", L"Ошибка чтения состояния" },
    { L"Cannot open ", L"Не удалось открыть " },
    { L"Active limit", L"Действующий лимит" },
    { L"OEM baseline", L"Штатный OEM-лимит" },
    { L"EXPERIMENTAL", L"ЭКСПЕРИМЕНТАЛЬНО" },
    { L" — verified", L" — проверено ранее" },
    { L"STOCK 140 W", L"ШТАТНЫЕ 140 Вт" },
    { L"Current F7:", L"Текущий F7:" },
    { L"Restore OEM", L"Вернуть OEM" },
    { L"    image:", L"    образ:" },
    { L" (current=", L" (текущее=" },
    { L"Applying ", L"Применение " },
    { L"OEM STOCK", L"ШТАТНЫЕ OEM-НАСТРОЙКИ" },
    { L"OEM stock", L"Заводской OEM" },
    { L"Profile:", L"Профиль:" },
    { L"Refresh", L"Обновить" },
    { L"APPLIED", L"ПРИМЕНЕНО" },
    { L"UNKNOWN", L"НЕИЗВЕСТНО" },
    { L"Apply ", L"Применить " },
    { L"Apply", L"Применить" },
    { L"GPU:", L"GPU:" },
    { L"N/A", L"Нет данных" },
    { L" W", L" Вт" },
};

/*
    Simplified-Chinese phrase table.

    WHERE: consumed by UiTranslate when the UI language is Chinese.
    WHY:   kept as its own table instead of a third column on kUiTranslations so
           the existing Russian table and its wording are never touched.

    Model is identical to the Russian table: a longest-prefix-first pass over the
    whole string, replacing every known English phrase wherever it appears (the
    details panel is one large concatenated string). Order therefore matters:
    a longer phrase must be listed before any shorter phrase that prefixes it
    (e.g. "Applying " before "Apply", "N/A / profile gated" before "N/A").
*/
struct UiTranslationZh { const wchar_t* en; const wchar_t* zh; };
static const UiTranslationZh kUiTranslationsZh[] = {
    { L"Recovery needs verification", L"恢复结果待确认" },
    { L"Recovery unverified after a memory fault.", L"内存访问异常，无法确认恢复结果。" },
    { L"Recovery unverified.", L"恢复结果未确认。" },
    { L"Rollback verified.", L"已验证回滚成功。" },
    { L"Rollback failed / ", L"回滚失败 / " },
    { L"Last apply", L"上次应用" },
    { L"Last restore", L"上次恢复" },
    { L"Read fault", L"读取异常" },
    { L"Power settings only affect the selected GPU. Experimental limits require independent validation.", L"功耗设置仅影响当前显卡。实验档位尚需实机验证。" },
    { L"Available controls", L"可调项目" },
    { L"RTX tuning", L"RTX 调校" },
    { L"Verify the selected limit before applying.", L"选择档位后，点击「应用」才会生效。" },
    { L"Current policy limit", L"当前策略上限" },
    { L"Factory power limit", L"出厂功耗上限" },
    { L"Pending selection", L"应用前可更改" },
    { L"Readback from driver", L"驱动回读值" },
    { L"Experimental targets require validation on your device.", L"实验档位需在本机验证。" },
    { L"System diagnostics", L"运行诊断" },
    { L"Restart helper", L"重启功耗服务" },
    { L"Driver help", L"驱动帮助" },
    { L"Restart GPU", L"重启显卡" },
    { L"Tuning controls", L"可调项目" },
    { L"Power service offline", L"功耗服务离线" },
    /* ---- dialogs and full sentences (most specific first) ---- */
    { L"COHERENT XMG v8 transaction: 7 Core/NVPCF + 6 Entry13 + 6 Entry14 targets. Each writer is guarded by CAS/readback and the backend performs reverse rollback on partial failure.\r\n\r\n",
      L"一致性 XMG v8 事务：7 个 Core/NVPCF + 6 个 Entry13 + 6 个 Entry14 目标。每个写入器均由 CAS/回读保护，后端在部分失败时执行反向回滚。\r\n\r\n" },
    { L"Apply clock/voltage tuning?\r\n\r\nEvery live structure is revalidated before SET and read back after SET. A failed stage triggers session-baseline rollback. GPU instability can still crash applications, the display driver, or Windows.",
      L"应用频率/电压超频？\r\n\r\n每个运行时结构在 SET 前都会重新校验，并在 SET 后回读。任一阶段失败都会触发会话基线回滚。GPU 不稳定仍可能导致应用程序、显示驱动或 Windows 崩溃。" },
    { L"Restart the NVIDIA display device?\r\n\r\nThe app will first restore the Nvpwr OEM power state and the captured NvAPI tuning baseline. The display can go black while Windows disables/enables the GPU.",
      L"重启 NVIDIA 显示设备？\r\n\r\n应用会先恢复 Nvpwr OEM 功耗状态和已捕获的 NvAPI 超频基线。当 Windows 禁用/启用 GPU 时，显示可能会短暂黑屏。" },
    { L"Nvpwr.sys is a test-signed kernel driver. The app does not bypass Secure Boot/DSE. For test builds: disable Secure Boot manually in UEFI, enable Windows TESTSIGNING using the supported BCD setting, then reboot. Restart only restarts the Nvpwr helper and requires OEM restore before unload. For a full NVIDIA runtime reset use a Windows reboot or the separate PnP restart script.",
      L"Nvpwr.sys 是测试签名的内核驱动。本程序不会绕过 Secure Boot/DSE。测试构建：在 UEFI 中手动关闭 Secure Boot，使用受支持的 BCD 设置开启 Windows TESTSIGNING，然后重启。\u201c重启\u201d仅重启 Nvpwr 助手，并在卸载前要求先恢复 OEM。如需彻底重置 NVIDIA 运行状态，请重启 Windows 或使用单独的 PnP 重启脚本。" },
    { L"EXPERIMENTAL / NOT LOAD-VALIDATED on this GPU profile. This can exceed the laptop OEM electrical and thermal design.\r\n\r\n",
      L"实验性 / 未在此 GPU 配置上通过负载验证。可能超出笔记本 OEM 的电气与散热设计。\r\n\r\n" },
    { L"All power modifications can exceed the laptop OEM electrical/thermal design. Use only with adequate cooling and power delivery.",
      L"所有功耗修改都可能超出笔记本 OEM 的电气/散热设计。请仅在散热与供电充足时使用。" },
    { L"RTX 4090: 150-250 W. 4080: 150-225 W. 4060/4070: 120-150 W. 4050: 115-140 W (40-series kernel path requires its own nvlddmkm build fingerprint, otherwise UNSUPPORTED NVIDIA DRIVER; NvAPI tuning still works). RTX 5050/5060/5070: 115-140 W experimental. 5070 Ti: 145-180 W. 5080/5090: 175-250 W via Nvpwr (250 W is not load-validated); a matching XMG platform also shows a coherent 250 W 19-target entry. 275 W remains locked without a coherent contract.",
      L"RTX 4090：150-250 W。4080：150-225 W。4060/4070：120-150 W。4050：115-140 W（40 系内核路径需要自己的 nvlddmkm 构建指纹，否则显示 UNSUPPORTED NVIDIA DRIVER；NvAPI 超频仍可用）。RTX 5050/5060/5070：115-140 W 实验性。5070 Ti：145-180 W。5080/5090：通过 Nvpwr 提供 175-250 W（250 W 未做负载验证）；在兼容的 XMG 平台上还会出现一致性 250 W 的 19 目标档。没有一致性契约时 275 W 保持锁定。" },
    { L"Choose a target, then click Apply. Selecting a value alone does not apply it.",
      L"选择目标功耗，然后点击\u201c应用\u201d。仅选择数值不会应用。" },
    { L"OEM restore failed. Nvpwr helper restart was refused. Reboot Windows to reconstruct OEM NVIDIA runtime state.",
      L"OEM 恢复失败。已拒绝重启 Nvpwr 助手。请重启 Windows 以重建 OEM NVIDIA 运行状态。" },
    { L"restart-nvidia-device.ps1 was not found next to the project/app.", L"在项目/app 目录旁未找到 restart-nvidia-device.ps1。" },
    { L"Could not start the supported Windows PnP restart script.", L"无法启动受支持的 Windows PnP 重启脚本。" },
    { L"NvAPI tuning restore failed; NVIDIA restart refused:\r\n", L"NvAPI 超频恢复失败；已拒绝重启 NVIDIA：\r\n" },

    /* ---- power-layer status messages ---- */
    { L"Restoring Nvpwr OEM state before coherent transaction...", L"在一致性事务前恢复 Nvpwr OEM 状态…" },
    { L"Applying coherent 250 W / 19-target contract...", L"正在应用一致性 250 W / 19 目标契约…" },
    { L"Rolling back coherent 250 W contract...", L"正在回滚一致性 250 W 契约…" },
    { L"Restoring OEM stock...", L"正在恢复 OEM 出厂设置…" },
    { L"Normalizing to OEM stock first...", L"先归一化到 OEM 出厂设置…" },
    { L"Preparing power transition...", L"正在准备功耗切换…" },
    { L"Coherent XMG rollback failed.\r\n\r\n", L"一致性 XMG 回滚失败。\r\n\r\n" },
    { L"\r\nNo Nvpwr write will be attempted over this state.", L"不会在此状态下尝试任何 Nvpwr 写入。" },
    { L"The coherent 250 W state was previously verified, but XMGPowerPatch is no longer queryable.\r\nFail-closed: Nvpwr restore is blocked. Re-enable the XMG runtime or reboot Windows.",
      L"一致性 250 W 状态此前已验证，但 XMGPowerPatch 已无法查询。\r\n故障关闭：Nvpwr 恢复被阻止。请重新启用 XMG 运行时或重启 Windows。" },
    { L"A previously verified coherent state is now INVALID/MIXED.\r\nFail-closed: narrow Nvpwr restore is blocked; use the coherent backend or reboot.",
      L"此前已验证的一致性状态现在为无效/混合。\r\n故障关闭：窄范围 Nvpwr 恢复被阻止；请使用一致性后端或重启系统。" },
    { L"XMG resolver reports an INVALID/MIXED power state.\r\nFail-closed: Nvpwr restore is blocked to avoid a partial Core/Entry13/Entry14 state.",
      L"XMG 解析器报告无效/混合的功耗状态。\r\n故障关闭：为避免出现部分 Core/Entry13/Entry14 状态，Nvpwr 恢复被阻止。" },
    { L"The XMG v8 coherent 250 W capability is not available for this exact GPU/platform/runtime.\r\nNo fallback 250 W MAX/UPPER/F7 write will be attempted.",
      L"此 GPU/平台/运行时并非完全匹配，无法使用 XMG v8 一致性 250 W 能力。\r\n不会尝试退回到 250 W MAX/UPPER/F7 写入。" },
    { L"XMG resolver reports an INVALID/MIXED state that cannot be attributed to the active Nvpwr helper.\r\nCoherent Apply is blocked with zero new writes.",
      L"XMG 解析器报告了无法归因于当前 Nvpwr 助手的无效/混合状态。\r\n一致性应用被阻止，不会进行任何新写入。" },
    { L"After Nvpwr normalization the XMG resolver did not establish FULL_STOCK.\r\nCoherent Apply remains blocked.",
      L"Nvpwr 归一化后，XMG 解析器仍未建立 FULL_STOCK。\r\n一致性应用仍被阻止。" },
    { L"Coherent 250 W transaction failed.\r\n\r\n", L"一致性 250 W 事务失败。\r\n\r\n" },
    { L"\r\n\r\nThe XMG backend performs CAS/readback and reverse rollback on partial failure.",
      L"\r\n\r\nXMG 后端在部分失败时会执行 CAS/回读与反向回滚。" },
    { L"A coherent 250 W state is known to be active, but the XMG runtime is unavailable.\r\nNormal Nvpwr writes are blocked until coherent rollback or reboot.",
      L"已知一致性 250 W 状态处于激活状态，但 XMG 运行时不可用。\r\n在完成一致性回滚或重启系统之前，普通 Nvpwr 写入被阻止。" },
    { L"Legacy coherent state could not be rolled back to FULL_STOCK.", L"旧版一致性状态无法回滚到 FULL_STOCK。" },
    { L"The coherent power state is INVALID/MIXED. Normal Nvpwr writes are blocked.", L"一致性功耗状态无效/混合。普通 Nvpwr 写入被阻止。" },
    { L"XMG resolver reports an INVALID/MIXED state. Normal Nvpwr writes are blocked.", L"XMG 解析器报告无效/混合状态。普通 Nvpwr 写入被阻止。" },
    { L"OEM stock state could not be verified after restore.", L"恢复后无法确认 OEM 出厂状态。" },
    { L"No further write is attempted. Use Restore stock or reboot if status is mixed.", L"不会进行进一步写入。若状态为混合状态，请使用\u201c恢复出厂设置\u201d或重启系统。" },
    { L"If this is an unrecognized external state, reboot Windows to reconstruct stock NVIDIA policy.", L"如果这是无法识别外部状态，请重启 Windows 以重建出厂 NVIDIA 策略。" },
    { L"Nvpwr driver is not open.", L"Nvpwr 驱动未打开。" },
    { L"Status query failed: ", L"状态查询失败：" },
    { L"Driver ABI mismatch: Nvpwr.sys reports status version ", L"驱动 ABI 不匹配：Nvpwr.sys 报告的状态版本为 " },
    { L" but this build expects ", L"，但此构建期望 " },
    { L". Rebuild and reload Nvpwr.sys (an older driver may still be loaded).", L"。请重新构建并重新加载 Nvpwr.sys（可能仍加载着旧版驱动）。" },

    /* ---- driver service lifecycle ---- */
    { L"Nvpwr.sys was not found.\r\n\r\n", L"未找到 Nvpwr.sys。\r\n\r\n" },
    { L"Checked next to UnifiedTuner.exe and the project dist/driver build folders.\r\n", L"已检查 UnifiedTuner.exe 所在目录以及项目 dist/driver 构建目录。\r\n" },
    { L"Run build.ps1 again and make sure Nvpwr.sys was produced.", L"请再次运行 build.ps1 并确认已生成 Nvpwr.sys。" },
    { L"\r\n\r\nRun UnifiedTuner.exe as administrator.", L"\r\n\r\n请以管理员身份运行 UnifiedTuner.exe。" },
    { L"Run UnifiedTuner.exe as administrator.", L"请以管理员身份运行 UnifiedTuner.exe。" },
    { L"\r\n\r\nThis build is test-signed and requires TESTSIGNING ON with Secure Boot disabled.", L"\r\n\r\n此构建为测试签名，需要开启 TESTSIGNING 并关闭 Secure Boot。" },
    { L"Driver service stopped while starting. Win32 service exit=", L"驱动服务在启动时停止。Win32 服务退出码=" },
    { L", driver exit=", L"，驱动退出码=" },
    { L"Timed out waiting for driver service state ", L"等待驱动服务状态超时 " },
    { L"Could not restart stale Nvpwr driver (stop failed): ", L"无法重启残留的 Nvpwr 驱动（停止失败）：" },
    { L"OpenSCManager failed: ", L"OpenSCManager 失败：" },
    { L"OpenService failed: ", L"OpenService 失败：" },
    { L"CreateService failed: ", L"CreateService 失败：" },
    { L"ChangeServiceConfig failed: ", L"ChangeServiceConfig 失败：" },
    { L"QueryServiceStatusEx failed: ", L"QueryServiceStatusEx 失败：" },
    { L"StartService failed (", L"StartService 失败（" },
    { L"Set power failed (", L"设置功耗失败（" },
    { L"Nvpwr restore failed (", L"Nvpwr 恢复失败（" },
    { L"Restore failed (", L"恢复失败（" },
    { L"Nvpwr service reached RUNNING but ", L"Nvpwr 服务已达到 RUNNING 状态，但 " },
    { L" is absent. Reboot once, then run UnifiedTuner.exe as administrator.", L" 缺失。请重启一次，然后以管理员身份运行 UnifiedTuner.exe。" },

    /* ---- state names (nvpwr_format.h) ---- */
    { L"ARMED / staging at OEM ceiling", L"已就绪 / 暂存于 OEM 上限" },
    { L"MIXED - click Restore stock", L"混合状态 - 请点击恢复出厂设置" },
    { L"UNSUPPORTED NVIDIA DRIVER", L"不支持的 NVIDIA 驱动" },
    { L"nvlddmkm.sys not found", L"未找到 nvlddmkm.sys" },
    { L"GPU context not found", L"未找到 GPU 上下文" },
    { L"CONTEXT INVALID", L"上下文无效" },
    { L"PRECONDITION NOT READY", L"前置条件未就绪" },
    { L"OEM STOCK", L"OEM 出厂设置" },
    { L"APPLIED", L"已应用" },
    { L"UNKNOWN", L"未知" },

    /* ---- status panel labels ---- */
    { L"APPLIED — 250.0 W coherent 19-target", L"已应用 — 250.0 W 一致性 19 目标" },
    { L"Power gate: this profile requires ", L"功耗门控：此配置文件要求 " },
    { L"an OEM baseline of exactly 115 W", L"OEM 基线恰好为 115 W" },
    { L"an OEM baseline of exactly 140 W", L"OEM 基线恰好为 140 W" },
    { L"an OEM baseline between 150 W and 175 W", L"OEM 基线介于 150 W 和 175 W 之间" },
    { L", but the live ceiling is ", L"，但当前上限为 " },
    { L" W. Nvpwr refuses to raise power on a platform it cannot match, so Apply stays ", L" W。Nvpwr 拒绝在无法匹配的平台上提升功耗，因此\u201c应用\u201d按钮保持" },
    { L"disabled. The advertised range for this profile is ", L"禁用。此配置文件标称范围为 " },
    { L"Matched KMD build:", L"匹配的 KMD 版本：" },
    { L"Resolved RVAs:", L"解析的 RVA：" },
    { L"Detected timestamp:", L"检测时间戳：" },
    { L"    image:", L"    映像：" },
    { L"Base / F7 input:", L"基准 / F7 输入：" },
    { L"Dynamic amount:", L"动态增量：" },
    { L"Upper ceiling:", L"上限值：" },
    { L"MAX effective:", L"MAX 有效值：" },
    { L"Current effective:", L"当前有效值：" },
    { L"Current F7:", L"当前 F7：" },
    { L"Predicted F7:", L"预测 F7：" },
    { L"NVIDIA status:", L"NVIDIA 状态：" },
    { L"Flags init/elig/amount:", L"标志 init/elig/amount：" },
    { L"OEM baseline:", L"OEM 基线：" },
    { L"Profile:", L"配置文件：" },
    { L"GPU:", L"GPU：" },

    /* ---- target drop-down entries ---- */
    { L"250 W — COHERENT 19-TARGET (XMG v8)", L"250 W — 一致性 19 目标（XMG v8）" },
    { L" — Nvpwr experimental", L" — Nvpwr 实验性" },
    { L"Detecting GPU / OEM baseline...", L"正在检测 GPU / OEM 基线…" },
    { L"OEM stock", L"OEM 出厂设置" },
    { L" — verified", L" — 已验证" },
    { L"140 W — Stock", L"140 W — 出厂" },
    { L"EXPERIMENTAL", L"实验性" },

    /* ---- static UI text (ui_theme.h / main.cpp) ---- */
    { L"4.1 Unified Tuner  /  TGP + Core/Memory + XBAR/MSVDD + GPC:XBAR",
      L"4.1 统一 RTX 调优器  /  TGP + 核心/显存 + XBAR/MSVDD + GPC:XBAR" },
    { L"ADVANCED RTX TUNING", L"高级 RTX 超频" },
    { L"GPU power settings", L"GPU 功耗设置" },
    { L"Starting driver...", L"正在启动驱动…" },
    { L"Running capability probes...", L"正在运行能力探测…" },
    { L"Driver could not be started", L"无法启动驱动" },
    { L"Power helper unavailable / NvAPI tuner still available", L"功耗助手不可用 / NvAPI 超频仍可用" },
    { L"Power status error / NvAPI tuner still available", L"功耗状态错误 / NvAPI 超频仍可用" },
    { L"Refreshing...", L"正在刷新…" },
    { L"Active limit", L"当前限制" },
    { L"OEM baseline", L"OEM 基线" },
    { L"Selected target", L"所选目标" },
    { L"Last successful status read", L"上次成功读取的状态" },
    { L"Existing application profile", L"现有应用配置" },
    { L"Not applied by selection", L"仅选择不会应用" },
    { L"Target power", L"目标功耗" },
    { L"Restore OEM", L"恢复 OEM" },
    { L"Restart Nvpwr driver", L"重启 Nvpwr 驱动" },
    { L"Driver mode help", L"驱动模式帮助" },
    { L"Restart NVIDIA device", L"重启 NVIDIA 设备" },
    { L"Technical details", L"技术详情" },
    { L"Apply tuning", L"应用超频" },
    { L"Reset tuning", L"重置超频" },
    { L"Core offset", L"核心偏移" },
    { L"Memory offset", L"显存偏移" },
    { L"XBAR offset", L"XBAR 偏移" },
    { L"MSVDD offset", L"MSVDD 偏移" },
    { L"NVVDD offset", L"NVVDD 偏移" },
    { L"GPC:XBAR ratio", L"GPC:XBAR 比例" },
    { L"-1000 .. +1000 MHz (layout-gated)", L"-1000 .. +1000 MHz（受布局限制）" },
    { L"-100 .. +100 mV request", L"-100 .. +100 mV 请求值" },
    { L"N/A / profile gated", L"无 / 受配置文件限制" },
    { L"Invalid Core offset.", L"核心偏移无效。" },
    { L"Invalid Memory offset.", L"显存偏移无效。" },
    { L"Invalid XBAR offset.", L"XBAR 偏移无效。" },
    { L"Invalid MSVDD offset.", L"MSVDD 偏移无效。" },
    { L"Invalid NVVDD offset.", L"NVVDD 偏移无效。" },
    { L"Invalid GPC:XBAR ratio.", L"GPC:XBAR 比例无效。" },
    { L"Tuning failed:\r\n", L"超频失败：\r\n" },
    { L"Tuning reset failed:\r\n", L"超频重置失败：\r\n" },
    { L"Tuning applied / readback verified", L"超频已应用 / 回读已验证" },
    { L"Tuning restored to session baseline", L"超频已恢复到会话基线" },
    { L"Confirm experimental power target", L"确认实验性功耗目标" },
    { L"Confirm power limit", L"确认功耗限制" },
    { L"Confirm tuning", L"确认超频" },
    { L"Nvpwr safety gate", L"Nvpwr 安全门控" },
    { L"Safety gate", L"安全门控" },
    { L"Driver mode", L"驱动模式" },
    { L"Nvpwr tuning", L"Nvpwr 超频" },
    { L"Tuning", L"超频" },

    /* ---- capability summary (TuningCapabilityText) ---- */
    { L"OC: Core ", L"超频：核心 " },
    { L" | Memory ", L" | 显存 " },
    { L" | XBAR ", L" | XBAR " },
    { L" | MSVDD ", L" | MSVDD " },
    { L" | NVVDD ", L" | NVVDD " },
    { L" | GPC:XBAR ", L" | GPC:XBAR " },
    { L"V/F info ", L"V/F 信息 " },
    { L" | ADC/rail ", L" | ADC/供电轨 " },
    { L" | XMG coherent 250 W ", L" | XMG 一致性 250 W " },
    { L" | 275 W LOCKED", L" | 275 W 已锁定" },
    { L"WRITE", L"可写" },
    { L"READ", L"可读" },

    /* ---- private-NvAPI presence probe ---- */
    { L"=== Private-NvAPI interface presence ===", L"=== 私有 NvAPI 接口存在性 ===" },
    { L"Pstates20 GET (core/memory/NVVDD)", L"Pstates20 GET（核心/显存/NVVDD）" },
    { L"Clock domains control GET (XBAR/MSVDD)", L"时钟域控制 GET（XBAR/MSVDD）" },
    { L"Clock domains control SET", L"时钟域控制 SET" },
    { L"Clock domains info", L"时钟域信息" },
    { L"GPC:XBAR propagation control GET", L"GPC:XBAR 传播控制 GET" },
    { L"GPC:XBAR propagation control SET", L"GPC:XBAR 传播控制 SET" },
    { L"GPC:XBAR propagation info", L"GPC:XBAR 传播信息" },
    { L"V/F points control GET", L"V/F 点控制 GET" },
    { L"V/F points control SET", L"V/F 点控制 SET" },
    { L"V/F points info", L"V/F 点信息" },
    { L"ADC/rail status", L"ADC/供电轨状态" },
    { L"ADC/rail information", L"ADC/供电轨信息" },
    { L"ADC/rail info", L"ADC/供电轨信息" },
    { L"Pstates20 SET", L"Pstates20 SET" },
    { L"NvAPI: unavailable", L"NvAPI：不可用" },
    { L"Presence only; no interface is called by this probe.", L"仅检测存在性；本探测不调用任何接口。" },
    { L"nvapi64.dll could not be loaded", L"无法加载 nvapi64.dll" },
    { L"nvapi_QueryInterface is missing", L"缺少 nvapi_QueryInterface" },
    { L"PRESENT", L"存在" },
    { L"MISSING", L"缺失" },

    /* ---- unified tuner telemetry ---- */
    { L"=== Unified RTX OC / telemetry ===", L"=== 统一 RTX 超频 / 遥测 ===" },
    { L"=== V/F curve (read-only P1) ===", L"=== V/F 曲线（只读 P1）===" },
    { L"=== Clock buffers (read-only P1b) ===", L"=== 时钟缓冲区（只读 P1b）===" },
    { L"NvAPI tuner: unavailable", L"NvAPI 超频：不可用" },
    { L"XBAR offset: ", L"XBAR 偏移：" },
    { L" | physical: ", L" | 物理值：" },
    { L"MSVDD request offset: ", L"MSVDD 请求偏移：" },
    { L"GPC:XBAR ratio: ", L"GPC:XBAR 比例：" },
    { L"V/F information: ", L"V/F 信息：" },
    { L" | control readback: ", L" | 控制回读：" },
    { L"ADC/rail information: ", L"ADC/供电轨信息：" },
    { L" | status: ", L" | 状态：" },
    { L"Probe notes: ", L"探测说明：" },
    { L"V/F info: UNAVAILABLE", L"V/F 信息：不可用" },
    { L"control GET: NOT READABLE", L"控制 GET：不可读" },
    { L"info version 0x", L"信息版本 0x" },
    { L"control version 0x", L"控制版本 0x" },
    { L" | point mask bits: ", L" | 点位掩码位数：" },
    { L" | buffer ", L" | 缓冲区 " },
    { L"non-zero dwords: ", L"非零双字：" },
    { L" | span +", L" | 跨度 +" },
    { L" | value range ", L" | 值范围 " },
    { L" | kHz-like ", L" | 类 kHz " },
    { L"packed (index<<16)|freq: ", L"打包 (index<<16)|freq：" },
    { L" (rejected)", L"（已排除）" },
    { L"detected slot stride: ", L"检测到的槽步长：" },
    { L" dwords (", L" 双字（" },
    { L" bytes), hits=", L" 字节），命中=" },
    { L", slots=", L"，槽数=" },
    { L"per-field: ", L"各字段：" },
    { L"slots:\r\n", L"槽：\r\n" },
    { L"curve values by slot index (", L"按槽索引的曲线值（" },
    { L" entries):\r\n", L" 项）：\r\n" },
    { L"payload:\r\n", L"载荷：\r\n" },
    { L"info buffer ", L"信息缓冲区 " },
    { L" bytes | span +", L" 字节 | 跨度 +" },
    { L" | values ", L" | 值 " },
    { L" | distinct ", L" | 不同值数 " },
    { L"info payload:\r\n", L"信息载荷：\r\n" },
    { L"info buffer: not profiled\r\n", L"信息缓冲区：未分析\r\n" },
    { L"ClockDomains control (GET)", L"时钟域控制（GET）" },
    { L"ClockDomains info (GET)", L"时钟域信息（GET）" },
    { L"Pstates20 (GET)", L"Pstates20（GET）" },
    { L"buffer too small", L"缓冲区过小" },
    { L"all zero", L"全为零" },
    { L"  bands: freqMHz(300..3500)=", L"  频段：freqMHz(300..3500)=" },
    { L"  freqKHz(3e5..3.5e6)=", L"  freqKHz(3e5..3.5e6)=" },
    { L"  volt_uV(3e5..1.1e6)=", L"  volt_uV(3e5..1.1e6)=" },
    { L"  small(1..256)=", L"  small(1..256)=" },
    { L"  stride ", L"  步长 " },
    { L"  per-field:", L"  各字段：" },
    { L"  sample:", L"  采样：" },

    /* ---- XMG runtime / transaction ---- */
    { L"=== XMGPowerPatch v8 semantic runtime ===", L"=== XMGPowerPatch v8 语义运行时 ===" },
    { L"Runtime: not installed/running\r\n", L"运行时：未安装/未运行\r\n" },
    { L"Runtime: present, protocol rejected\r\n", L"运行时：存在，但协议被拒绝\r\n" },
    { L"Protocol:", L"协议：" },
    { L"Overall status:", L"总体状态：" },
    { L"Platform gate:", L"平台门控：" },
    { L"PCI identity:", L"PCI 标识：" },
    { L"NVIDIA/NVPCF status:", L"NVIDIA/NVPCF 状态：" },
    { L"Generation stable:", L"代际稳定：" },
    { L"NVIDIA resolver:", L"NVIDIA 解析器：" },
    { L"NVPCF resolver:", L"NVPCF 解析器：" },
    { L"Layout source:", L"布局来源：" },
    { L"Layout validation:", L"布局校验：" },
    { L"Type07 evidence:", L"Type07 证据：" },
    { L"Capabilities:", L"能力：" },
    { L"State:", L"状态：" },
    { L"Type07 pair:", L"Type07 配对：" },
    { L"250 W contract gate:", L"250 W 契约门控：" },
    { L"PASS capability / coherent writer available", L"通过能力 / 一致性写入器可用" },
    { L"FAIL/UNAVAILABLE", L"失败/不可用" },
    { L"XMG validation note:  2C18 / RTX 5090 Laptop is marked live-verified by the supplied package.\r\n",
      L"XMG 验证说明：  随附包将 2C18 / RTX 5090 Laptop 标记为已实机验证。\r\n" },
    { L"XMG validation note:  2C19 / RTX 5080 Laptop implementation is present, separate live validation is marked pending.\r\n",
      L"XMG 验证说明：  2C19 / RTX 5080 Laptop 实现已提供，单独的实机验证标记为待定。\r\n" },
    { L"Query safety counters: kernel=", L"查询安全计数器：kernel=" },
    { L"275 W contract:       NOT ESTABLISHED by the supplied XMG package; write remains disabled.\r\n",
      L"275 W 契约：       随附 XMG 包未建立该契约；写入保持禁用。\r\n" },
    { L"XMG coherent transaction: operation=", L"XMG 一致性事务：operation=" },
    { L" patch_status=", L" patch_status=" },
    { L" post_kernel=", L" post_kernel=" },
    { L" post_query=", L" post_query=" },
    { L" result=", L" result=" },
    { L" writers=", L" writers=" },
    { L" contract=", L" contract=" },
    { L" error=", L" error=" },
    { L"SUCCESS", L"成功" },
    { L"XMGPowerPatch device is not available (Win32 ", L"XMGPowerPatch 设备不可用（Win32 " },
    { L"XMG QUERY IOCTL failed (Win32 ", L"XMG QUERY IOCTL 失败（Win32 " },
    { L"XMG runtime protocol/size mismatch", L"XMG 运行时协议/大小不匹配" },
    { L"XMGPowerPatch coherent backend is not available (Win32 ", L"XMGPowerPatch 一致性后端不可用（Win32 " },
    { L"XMG coherent transaction IOCTL failed (Win32 ", L"XMG 一致性事务 IOCTL 失败（Win32 " },
    { L"XMG coherent transaction protocol/size mismatch", L"XMG 一致性事务协议/大小不匹配" },
    { L"XMG transaction returned a result outside the audited v8 250 W contract", L"XMG 事务返回的结果超出已审计的 v8 250 W 契约" },
    { L"XMG post-transaction resolver query failed semantic validation", L"XMG 事务后解析器查询未通过语义校验" },
    { L"XMG coherent transaction completed but final contract verification failed", L"XMG 一致性事务已完成，但最终契约校验失败" },
    { L"XMG 250 W preflight semantic gate failed", L"XMG 250 W 预检语义门控失败" },
    { L"XMG state is mixed/partial; coherent Apply is blocked", L"XMG 状态为混合/部分；一致性应用被阻止" },
    { L"XMG rollback preflight semantic gate failed", L"XMG 回滚预检语义门控失败" },
    { L"XMG state is mixed/partial; coherent Rollback is blocked", L"XMG 状态为混合/部分；一致性回滚被阻止" },
    { L"Installed XMG runtime driver was not found under ProgramData", L"在 ProgramData 下未找到已安装的 XMG 运行时驱动" },
    { L"An existing XMGPowerPatch service points to an unexpected driver path; refusing to replace it.", L"已存在的 XMGPowerPatch 服务指向了意外的驱动路径；拒绝替换。" },
    { L"QueryServiceStatusEx(XMGPowerPatch) failed.", L"QueryServiceStatusEx(XMGPowerPatch) 失败。" },
    { L"XMGPowerPatch service did not reach RUNNING state.", L"XMGPowerPatch 服务未达到 RUNNING 状态。" },
    { L"XMGPowerPatch service is running but the device interface is unavailable.", L"XMGPowerPatch 服务正在运行，但设备接口不可用。" },
    { L"OpenSCManager failed (", L"OpenSCManager 失败（" },
    { L"OpenService(XMGPowerPatch) failed (", L"OpenService(XMGPowerPatch) 失败（" },
    { L"CreateService(XMGPowerPatch) failed (", L"CreateService(XMGPowerPatch) 失败（" },
    { L"StartService(XMGPowerPatch) failed (", L"StartService(XMGPowerPatch) 失败（" },

    /* ---- short shared tokens (must come last) ---- */
    { L"Reason: ", L"原因：" },
    { L"identity=", L"identity=" },
    { L" index=", L" index=" },
    { L" embedded=", L" embedded=" },
    { L" id=0x", L" id=0x" },
    { L"  selector", L"  选择器" },
    { L"INVALID_MIXED_OR_PARTIAL", L"无效_混合或部分" },
    { L"LEGACY_CORE_TARGET_TYPE07_STOCK", L"旧版核心目标_Type07_出厂" },
    { L"RUNTIME_VALIDATED_THIS_RUN", L"本次运行已校验" },
    { L"UNAVAILABLE", L"不可用" },
    { L"VALIDATED_REFERENCE", L"已验证参考" },
    { L"KNOWN_REFERENCE", L"已知参考" },
    { L"RUNTIME_DISCOVERY", L"运行时发现" },
    { L"FULL_STOCK", L"完全出厂" },
    { L"FULL_TARGET", L"完全目标" },
    { L"INVALID", L"无效" },
    { L"VALID", L"有效" },
    { L"AVAILABLE", L"可用" },
    { L"PASS", L"通过" },
    { L"FAIL", L"失败" },
    { L"YES", L"是" },
    { L"NO", L"否" },
    { L"Unknown error", L"未知错误" },
    { L"Unknown NVIDIA GPU", L"未知 NVIDIA GPU" },
    { L"Unsupported / unknown", L"不支持 / 未知" },
    { L"Status and details", L"状态与详情" },
    { L"Applying ", L"正在应用 " },
    { L"Restoring stock 140 W...", L"正在恢复出厂 140 W…" },
    { L"Restoring stock...", L"正在恢复出厂设置…" },
    { L"Apply ", L"应用 " },
    { L"Apply", L"应用" },
    { L"Refresh", L"刷新" },
    { L"N/A", L"不可用" },
};

template <typename T, typename Pick>
static std::wstring UiScanPhrases(const std::wstring& original,const T* table,size_t count,Pick pick) {
    std::wstring result;
    for(size_t pos=0;pos<original.size();) {
        bool found=false;
        for(size_t i=0;i<count;++i) {
            size_t length=wcslen(table[i].en);
            bool unitBoundary = wcscmp(table[i].en,L" W")!=0 || pos+length>=original.size() ||
                !((original[pos+length]>=L'A' && original[pos+length]<=L'Z') || (original[pos+length]>=L'a' && original[pos+length]<=L'z'));
            if(unitBoundary && original.compare(pos,length,table[i].en)==0) {
                result+=pick(table[i]);pos+=length;found=true;break;
            }
        }
        if(!found) result+=original[pos++];
    }
    return result;
}
static std::wstring UiTranslate(const std::wstring& original) {
    if(g_uiLanguage==0) return original;
    if(g_uiLanguage==1)
        return UiScanPhrases(original,kUiTranslations,sizeof(kUiTranslations)/sizeof(kUiTranslations[0]),
            [](const UiTranslation& t){return t.ru;});
    return UiScanPhrases(original,kUiTranslationsZh,sizeof(kUiTranslationsZh)/sizeof(kUiTranslationsZh[0]),
        [](const UiTranslationZh& t){return t.zh;});
}
static BOOL UiSetText(HWND h,const wchar_t* value) {
    if(h==g_state && g_summaryValue[0]) {
        for(int i=0;i<2;++i) {
            g_uiText[g_summaryValue[i]]=L"N/A";
            SetWindowTextW(g_summaryValue[i],UiTranslate(L"N/A").c_str());
        }
        UiSetStateColor(kUiAccent);
        InvalidateRect(GetParent(h),nullptr,FALSE);
    }
    g_uiText[h]=value?value:L"";
    return SetWindowTextW(h,UiTranslate(g_uiText[h]).c_str());
}
static int UiMessage(HWND owner,const wchar_t* text,const wchar_t* title,UINT flags) {
    return MessageBoxW(owner,UiTranslate(text?text:L"").c_str(),UiTranslate(title?title:L"").c_str(),flags);
}
static int UiScale(int value) { return MulDiv(value,g_uiDpi,96); }
static std::wstring UiSettingsPath() {
    wchar_t base[MAX_PATH]{};
    DWORD n=GetEnvironmentVariableW(L"LOCALAPPDATA",base,MAX_PATH);
    if(!n || n>=MAX_PATH) return L"";
    std::wstring folder=std::wstring(base)+L"\\NvpwrControlUI";
    if(!CreateDirectoryW(folder.c_str(),nullptr) && GetLastError()!=ERROR_ALREADY_EXISTS) return L"";
    return folder+L"\\settings.ini";
}
static HFONT UiMakeFont(int px,int weight,const wchar_t* face) {
    return CreateFontW(-UiScale(px),0,0,0,weight,FALSE,FALSE,FALSE,DEFAULT_CHARSET,
        OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,DEFAULT_PITCH,face);
}
static int CALLBACK UiFontEnumProc(const LOGFONTW*,const TEXTMETRICW*,DWORD,LPARAM data) {
    *reinterpret_cast<bool*>(data)=true;
    return 0;
}
static bool UiFontExists(const wchar_t* face) {
    HDC dc=GetDC(nullptr);if(!dc)return false;
    LOGFONTW lf{};lf.lfCharSet=DEFAULT_CHARSET;
    wcsncpy_s(lf.lfFaceName,face,_TRUNCATE);
    bool found=false;
    EnumFontFamiliesExW(dc,&lf,UiFontEnumProc,reinterpret_cast<LPARAM>(&found),0);
    ReleaseDC(nullptr,dc);
    return found;
}
/*
    Win11 ships the Segoe UI Variable optical families (Display for headings,
    Text for body). CreateFontW silently substitutes an arbitrary face when a
    name is missing, which would look worse than plain Segoe UI on Windows 10, so
    the availability is probed once and the fallback is chosen explicitly.
*/
static const wchar_t* UiBodyFace() {
    static const wchar_t* face=nullptr;
    if(!face)face=UiFontExists(L"Segoe UI Variable Text")?L"Segoe UI Variable Text":L"Segoe UI";
    return face;
}
static const wchar_t* UiDisplayFace() {
    static const wchar_t* face=nullptr;
    if(!face)face=UiFontExists(L"Segoe UI Variable Display")?L"Segoe UI Variable Display":L"Segoe UI";
    return face;
}
static const wchar_t* UiMonoFace() {
    static const wchar_t* face=nullptr;
    if(!face)face=UiFontExists(L"Cascadia Mono")?L"Cascadia Mono":L"Consolas";
    return face;
}
static void UiCreateFonts() {
    if(g_uiFont)DeleteObject(g_uiFont);
    if(g_uiHeadingFont)DeleteObject(g_uiHeadingFont);
    if(g_uiStateFont)DeleteObject(g_uiStateFont);
    if(g_uiMetricFont)DeleteObject(g_uiMetricFont);
    if(g_uiCaptionFont)DeleteObject(g_uiCaptionFont);
    if(g_uiMonoFont)DeleteObject(g_uiMonoFont);
    /*
        Chinese has no glyphs in Segoe UI/Consolas, so the UI relies on font
        linking there. Selecting Microsoft YaHei explicitly keeps the CJK text
        crisp and avoids tofu on systems with no CJK font linking.
    */
    const wchar_t* uiFace=UiIsChinese()?L"Microsoft YaHei UI":UiBodyFace();
    const wchar_t* headFace=UiIsChinese()?L"Microsoft YaHei UI":UiDisplayFace();
    const wchar_t* monoFace=UiIsChinese()?L"Microsoft YaHei":UiMonoFace();
    /* Win11 type ramp: 13 caption / 15 body / 19 subtitle / 28 display / 30 title */
    g_uiCaptionFont=UiMakeFont(13,FW_NORMAL,uiFace);
    g_uiFont       =UiMakeFont(15,FW_NORMAL,uiFace);
    g_uiStateFont  =UiMakeFont(17,FW_SEMIBOLD,headFace);
    g_uiMetricFont =UiMakeFont(30,FW_SEMIBOLD,headFace);
    g_uiHeadingFont=UiMakeFont(25,FW_SEMIBOLD,headFace);
    g_uiMonoFont   =UiMakeFont(13,FW_NORMAL,monoFace);
}
static void UiComboMetrics(); /* defined with the ownerdraw combo chrome below */
static void UiFont(HWND h,HFONT font=nullptr) { if(h)SendMessageW(h,WM_SETFONT,(WPARAM)(font?font:g_uiFont),TRUE); }
static void UiApplyFonts() {
    for(const auto& item:g_uiText) if(IsWindow(item.first))UiFont(item.first,g_uiCaptionFont);
    UiFont(g_title,g_uiHeadingFont);
    UiFont(g_state,g_uiFont);
    for(int i=0;i<3;++i){
        UiFont(g_summaryLabel[i],g_uiCaptionFont);
        UiFont(g_summaryValue[i],g_uiMetricFont);
        UiFont(g_summaryHint[i],g_uiCaptionFont);
    }
    UiFont(g_subtitle,g_uiFont);
    UiFont(g_label,g_uiStateFont);
    UiFont(g_hint,g_uiCaptionFont);
    UiFont(g_details,g_uiStateFont);UiFont(g_exportHardware);
    UiFont(g_note,g_uiCaptionFont);
    UiFont(g_wEdit);UiFont(g_wUnit,g_uiCaptionFont);
    for(auto c:{g_guardTitle,g_sampleTitle,g_advanced})UiFont(c,g_uiStateFont);
    for(auto c:{g_step[0],g_step[1],g_platformUnit,g_platformStep[0],g_platformStep[1],g_platformLabel,g_platformNote,g_guardLabel[0],g_guardLabel[1],g_guardHelp,g_ocCurrent[0],g_ocCurrent[1],g_advHelp})UiFont(c,g_uiCaptionFont);
    for(auto c:{g_guardEdit[0],g_guardEdit[1],g_platformEdit,g_nvEdit,g_discard,g_curveLink})UiFont(c);
    for(auto h:g_quick)UiFont(h,g_uiCaptionFont);
    UiFont(g_footer,g_uiCaptionFont);
    for(auto h:g_nav)UiFont(h);
    UiFont(g_curveToggle);UiFont(g_applyAll);
    for(auto h:{g_limits,g_tuneNote,g_trayHint})UiFont(h,g_uiCaptionFont);
    UiFont(g_language);UiFont(g_adapter);UiFont(g_combo);UiFont(g_status,g_uiMonoFont);
    UiFont(g_tuningInfo,g_uiCaptionFont);
    UiFont(g_restore);UiFont(g_refresh);UiFont(g_restart);UiFont(g_driverHelp);
    UiFont(g_tuneTitle,g_uiStateFont);UiFont(g_tuneReset);UiFont(g_restartNvidia);
    for(int i=0;i<6;++i){UiFont(g_tuneLabel[i],g_uiCaptionFont);UiFont(g_tuneEdit[i]);UiFont(g_tuneRange[i],g_uiCaptionFont);}
    UiComboMetrics();
}
static void UiSetDpi(UINT dpi) {
    if(!dpi)dpi=96;
    if((int)dpi==g_uiDpi && g_uiFont)return;
    g_uiDpi=(int)dpi;
    UiCreateFonts();
    UiApplyFonts();
}
static UINT UiFittedDpi(UINT requested,const RECT& area){
    const int limit=(std::min)(int((area.right-area.left)*96/940),int((area.bottom-area.top)*96/717));
    return (std::min)(requested,UINT((std::max)(72,limit)));
}
static void UiInit() {
    HDC dc=GetDC(nullptr);if(dc) { g_uiDpi=GetDeviceCaps(dc,LOGPIXELSY);ReleaseDC(nullptr,dc); }
    RECT area{};if(SystemParametersInfoW(SPI_GETWORKAREA,0,&area,0))g_uiDpi=UiFittedDpi(g_uiDpi,area);
    std::wstring path=UiSettingsPath();
    /* Default from the OS UI language, then let a saved choice override it. */
    const LANGID lang=PRIMARYLANGID(GetUserDefaultUILanguage());
    g_uiLanguage=(lang==LANG_RUSSIAN)?1:((lang==LANG_CHINESE)?2:0);
    if(!path.empty()) {
        int stored=GetPrivateProfileIntW(L"Interface",L"Language",-1,path.c_str());
        /* Honour the pre-Chinese key so existing Russian installs keep working. */
        if(stored<0) stored=GetPrivateProfileIntW(L"Interface",L"Russian",g_uiLanguage==1?1:0,path.c_str())!=0?1:0;
        if(stored>=0 && stored<=2) g_uiLanguage=stored;
    }
    UiCreateFonts();

    g_uiBackground=CreateSolidBrush(kUiBackground);
    g_uiCard=CreateSolidBrush(kUiCard);
    g_uiCardInset=CreateSolidBrush(kUiCardInset);
    UiSetStateColor(g_uiStateColor);
}
static void UiPlace(HWND h,int x,int y,int w,int height) { MoveWindow(h,UiScale(x),UiScale(y),UiScale(w),UiScale(height),TRUE); }

/*
    Window chrome (Win11): rounded frame plus the immersive dark title bar, so
    the system caption matches the app surface instead of staying light.
    Attributes are ignored by builds that do not know them, so the calls are
    unconditional and their failures are harmless.
*/
static void UiApplyWindowChrome(HWND hwnd) {
    if(!hwnd)return;
    BOOL dark=TRUE;
    DwmSetWindowAttribute(hwnd,20 /*DWMWA_USE_IMMERSIVE_DARK_MODE*/,&dark,sizeof(dark));
    DwmSetWindowAttribute(hwnd,19 /*DWMWA_USE_IMMERSIVE_DARK_MODE (pre-20H1)*/,&dark,sizeof(dark));
    int corner=2 /*DWMWCP_ROUND*/;
    DwmSetWindowAttribute(hwnd,33 /*DWMWA_WINDOW_CORNER_PREFERENCE*/,&corner,sizeof(corner));
}

/* --- card chrome + owner-draw buttons ----------------------------------- */

static void UiAddCard(int x,int y,int w,int h,bool inset=false, HWND field=nullptr) {
    if(g_uiCardCount>=16)return;
    g_uiCards[g_uiCardCount].x=x;g_uiCards[g_uiCardCount].y=y;
    g_uiCards[g_uiCardCount].w=w;g_uiCards[g_uiCardCount].h=h;
    g_uiCards[g_uiCardCount].inset=inset;
    g_uiCards[g_uiCardCount].field=field;
    ++g_uiCardCount;
}
static void UiPaintFrame(HDC dc) {
    if(!dc)return;
    const int radius=UiScale(kUiRadiusCard);
    HPEN borderPen=CreatePen(PS_SOLID,1,kUiBorderSoft);
    HGDIOBJ oldPen=SelectObject(dc,borderPen);
    for(int i=0;i<g_uiCardCount;++i) {
        const UiCardRect& c=g_uiCards[i];
        HGDIOBJ oldBrush=SelectObject(dc,c.inset?g_uiCardInset:g_uiCard);
        const int arc=c.field?UiScale(12):radius;
        if(c.field){
            SelectObject(dc,GetStockObject(DC_PEN));
            SetDCPenColor(dc,GetFocus()==c.field?kUiAccent:IsWindowEnabled(c.field)?kUiBorder:kUiBorderSoft);
        }
        RoundRect(dc,UiScale(c.x),UiScale(c.y),UiScale(c.x+c.w),UiScale(c.y+c.h),arc,arc);
        SelectObject(dc,borderPen);
        SelectObject(dc,oldBrush);
    }
    SelectObject(dc,oldPen);
    DeleteObject(borderPen);

    // The header mark and the three metric glyphs use the same logical DPI grid.
    auto line=[&](int x,int y,int x2,int y2){
        MoveToEx(dc,UiScale(x),UiScale(y),nullptr);LineTo(dc,UiScale(x2),UiScale(y2));
    };
    HPEN stroke=CreatePen(PS_SOLID,UiScale(2),kUiAccent);
    HGDIOBJ priorPen=SelectObject(dc,stroke);
    HGDIOBJ priorBrush=SelectObject(dc,GetStockObject(NULL_BRUSH));
    HBRUSH logo=CreateSolidBrush(kUiAccent);
    SelectObject(dc,logo);
    RoundRect(dc,UiScale(23),UiScale(21),UiScale(62),UiScale(60),UiScale(16),UiScale(16));
    SelectObject(dc,GetStockObject(NULL_BRUSH));
    DeleteObject(logo);
    HPEN ink=CreatePen(PS_SOLID,UiScale(3),kUiBackground);
    SelectObject(dc,ink);
    line(30,42,36,42);line(36,42,40,32);line(40,32,45,49);line(45,49,49,39);line(49,39,55,39);
    SelectObject(dc,stroke);DeleteObject(ink);
    for(int i=0;g_page==0 && i<3 && i<g_uiCardCount;i++){
        const auto& c=g_uiCards[i];int x=c.x+c.w-29,y=c.y+24;
        auto ring=[&](int r){Ellipse(dc,UiScale(x-r),UiScale(y-r),UiScale(x+r),UiScale(y+r));};
        if(i==0){line(x-10,y+2,x-5,y+2);line(x-5,y+2,x-2,y-7);line(x-2,y-7,x+2,y+7);line(x+2,y+7,x+5,y);line(x+5,y,x+10,y);}
        if(i==1){line(x-8,y+6,x+8,y+6);line(x-6,y+1,x-6,y-4);line(x,y+1,x,y-8);line(x+6,y+1,x+6,y-2);}
        if(i==2){ring(8);ring(3);line(x+3,y-3,x+10,y-10);}
    }
    SelectObject(dc,priorBrush); SelectObject(dc,priorPen); DeleteObject(stroke);

    if(g_uiStatePill.w>0) {
        const int pillH=g_uiStatePill.h;
        HPEN pillPen=CreatePen(PS_SOLID,1,g_uiStateColor);
        HGDIOBJ op=SelectObject(dc,pillPen);
        HGDIOBJ ob=SelectObject(dc,g_uiStateBrush?g_uiStateBrush:g_uiCardInset);
        RoundRect(dc,UiScale(g_uiStatePill.x),UiScale(g_uiStatePill.y),
            UiScale(g_uiStatePill.x+g_uiStatePill.w),UiScale(g_uiStatePill.y+pillH),
            UiScale(pillH),UiScale(pillH));
        SelectObject(dc,ob);
        SelectObject(dc,op);
        DeleteObject(pillPen);

        HBRUSH dot=CreateSolidBrush(g_uiStateColor);
        HGDIOBJ od=SelectObject(dc,dot);
        HGDIOBJ odp=SelectObject(dc,GetStockObject(NULL_PEN));
        const int cx=UiScale(g_uiStatePill.x+22),cy=UiScale(g_uiStatePill.y+pillH/2),dr=UiScale(5);
        Ellipse(dc,cx-dr,cy-dr,cx+dr,cy+dr);
        SelectObject(dc,od);SelectObject(dc,odp);
        DeleteObject(dot);
    }
}
/*
    Win11 rounds control popups. A combo drop-down is its own window, so the
    shape can only come from a window region; it is re-applied whenever the popup
    is resized. Redraw is suppressed because this runs from the popup's paint.
*/
static HWND g_uiPopupList=nullptr;
static int g_uiPopupW=0,g_uiPopupH=0;
static void UiRoundComboPopup(HWND listbox) {
    if(!listbox)return;
    RECT r{};
    if(!GetWindowRect(listbox,&r))return;
    const int w=r.right-r.left,h=r.bottom-r.top;
    if(w<48||h<24)return;
    if(listbox==g_uiPopupList&&w==g_uiPopupW&&h==g_uiPopupH)return;
    const int radius=UiScale(kUiRadiusCard);
    HRGN region=CreateRoundRectRgn(0,0,w+1,h+1,radius,radius);
    if(!region)return;
    if(SetWindowRgn(listbox,region,FALSE)){g_uiPopupList=listbox;g_uiPopupW=w;g_uiPopupH=h;}
    else DeleteObject(region);
}

/* Single place that decides every control's foreground/background. */
static HBRUSH UiCtlColor(UINT msg,HDC dc,HWND control) {
    COLORREF fg=kUiText,bg=kUiCard;
    HBRUSH brush=g_uiCard;
    const bool onPage=(control==g_title||control==g_subtitle||
                       control==g_footer||control==g_trayHint||control==g_language);
    if(onPage){bg=kUiBackground;brush=g_uiBackground;}
    if(control==g_state){
        fg=g_uiStateColor;bg=UiBlend(g_uiStateColor,kUiCardInset,20);
        brush=g_uiStateBrush?g_uiStateBrush:g_uiCardInset;
    } else if(control==Perf::fields[0] || control==Perf::fields[1] || control==CpuUi::edit[0] || control==CpuUi::edit[1] || control==CpuUi::edit[2] || control==CpuUi::edit[3] || control==g_wEdit || control==g_wUnit || control==g_platformUnit || control==g_guardEdit[0] || control==g_guardEdit[1] || control==g_nvEdit || control==g_platformEdit){fg=kUiText;bg=kUiCardInset;brush=g_uiCardInset;}
    else if(control==g_status){fg=kUiTextDim;bg=kUiCardInset;brush=g_uiCardInset;}
    else if(control==g_limits||control==g_trayHint||control==g_advHelp||control==g_guardHelp)fg=kUiTextMuted;
    else if(control==g_ocCurrent[0] || control==g_ocCurrent[1])fg=kUiAccent;
    else if(control==g_tuneNote)fg=RGB(164,204,251);
    else if(control==g_subtitle||control==g_hint||control==g_note||
            control==g_footer||control==g_tuningInfo)fg=kUiTextDim;
    else if(control==CpuUi::text[1])fg=RGB(137,188,255);
    else if(control==CpuUi::text[7])fg=RGB(208,168,255);
    else if(control==CpuUi::text[22] || control==CpuUi::text[13] || control==CpuUi::text[20] || control==CpuUi::text[21])fg=kUiTextMuted;
    else if(control==CpuUi::text[19])fg=kUiAccent;
    else if(control==g_summaryValue[0])fg=kUiAccent;
    else if(control==g_summaryValue[2])fg=RGB(141,193,255);
    else if(control==g_summaryLabel[0]||control==g_summaryLabel[1]||control==g_summaryLabel[2])fg=kUiTextDim;
    else if(control==g_summaryHint[0]||control==g_summaryHint[1]||control==g_summaryHint[2])fg=kUiTextMuted;
    for(int i=0;i<6;++i) {
        if(control==g_tuneEdit[i]){fg=IsWindowEnabled(control)?kUiText:kUiTextMuted;bg=kUiCardInset;brush=g_uiCardInset;}
        else if(control==g_tuneRange[i]||control==g_tuneLabel[i])fg=kUiTextDim;
    }
    if(msg==WM_CTLCOLORLISTBOX){bg=kUiCard;brush=g_uiCard;UiRoundComboPopup(control);}
    if(dc){SetTextColor(dc,fg);SetBkColor(dc,bg);}
    return brush;
}
static LRESULT CALLBACK UiButtonProc(HWND h,UINT msg,WPARAM wp,LPARAM lp,UINT_PTR id,DWORD_PTR /*ref*/) {
    switch(msg) {
    case WM_MOUSEMOVE: {
        UiBtnState& s=g_uiButtons[h];
        if(!s.hot){
            s.hot=true;InvalidateRect(h,nullptr,TRUE);
            TRACKMOUSEEVENT tme{};tme.cbSize=sizeof(tme);tme.dwFlags=TME_LEAVE;
            tme.hwndTrack=h;TrackMouseEvent(&tme);
        }
        break; }
    case WM_MOUSELEAVE: {
        UiBtnState& s=g_uiButtons[h];
        if(s.hot||s.pressed){s.hot=false;s.pressed=false;InvalidateRect(h,nullptr,TRUE);}
        break; }
    case WM_LBUTTONDOWN: if(!g_uiButtons[h].pressed){g_uiButtons[h].pressed=true;InvalidateRect(h,nullptr,TRUE);} break;
    case WM_LBUTTONUP: if(g_uiButtons[h].pressed){g_uiButtons[h].pressed=false;InvalidateRect(h,nullptr,TRUE);} break;
    case WM_NCDESTROY: RemovePropW(h,L"UT.Selected");g_uiButtons.erase(h);RemoveWindowSubclass(h,UiButtonProc,id); break;
    }
    return DefSubclassProc(h,msg,wp,lp);
}
static void UiAttachButton(HWND h) {
    if(!h)return;
    LONG_PTR style=GetWindowLongPtrW(h,GWL_STYLE);
    style=(style&~(LONG_PTR)0xF)|BS_OWNERDRAW;
    SetWindowLongPtrW(h,GWL_STYLE,style);
    g_uiButtons[h]=UiBtnState{};
    SetWindowSubclass(h,UiButtonProc,(UINT_PTR)1,(DWORD_PTR)0);
}
// Keep the native trackbar's keyboard, mouse and accessibility behaviour.
static LRESULT UiTrackbar(NMCUSTOMDRAW* draw){
    if(!draw || draw->hdr.code!=NM_CUSTOMDRAW)return CDRF_DODEFAULT;
    if(draw->dwDrawStage==CDDS_PREPAINT)return CDRF_NOTIFYITEMDRAW;
    if(draw->dwDrawStage!=CDDS_ITEMPREPAINT)return CDRF_DODEFAULT;
    const HWND h=draw->hdr.hwndFrom;
    const bool enabled=IsWindowEnabled(h)!=FALSE;
    RECT thumb{};SendMessageW(h,TBM_GETTHUMBRECT,0,(LPARAM)&thumb);
    const int mid=(thumb.top+thumb.bottom)/2,x=(thumb.left+thumb.right)/2;
    if(draw->dwItemSpec==TBCD_CHANNEL){
        RECT rail=draw->rc;
        rail.top=mid-UiScale(2);rail.bottom=mid+UiScale(2);
        auto brush=CreateSolidBrush(kUiBorder);FillRect(draw->hdc,&rail,brush);DeleteObject(brush);
        rail.right=x;
        brush=CreateSolidBrush(enabled?kUiAccent:kUiTextMuted);FillRect(draw->hdc,&rail,brush);DeleteObject(brush);
        return CDRF_SKIPDEFAULT;
    }
    if(draw->dwItemSpec==TBCD_THUMB){
        const int radius=UiScale(6);
        const int saved=SaveDC(draw->hdc);
        SelectObject(draw->hdc,GetStockObject(DC_BRUSH));SelectObject(draw->hdc,GetStockObject(DC_PEN));
        SetDCBrushColor(draw->hdc,enabled?kUiAccent:kUiTextMuted);
        SetDCPenColor(draw->hdc,GetFocus()==h?kUiText:kUiCard);
        Ellipse(draw->hdc,x-radius,mid-radius,x+radius,mid+radius);
        RestoreDC(draw->hdc,saved);return CDRF_SKIPDEFAULT;
    }
    return CDRF_DODEFAULT;
}
static bool g_drafts[3]{};
static void UiDrawButton(const DRAWITEMSTRUCT* dis) {
    if(!dis||dis->CtlType!=ODT_BUTTON)return;
    HWND h=dis->hwndItem;
    const bool disabled=(dis->itemState&ODS_DISABLED)!=0;
    const bool focused=(dis->itemState&ODS_FOCUS)!=0;
    auto it=g_uiButtons.find(h);
    const bool hot=(it!=g_uiButtons.end())&&it->second.hot&&!disabled;
    const bool down=(it!=g_uiButtons.end())&&it->second.pressed&&!disabled;
    const int id=GetDlgCtrlID(h);
    const bool tab=id>=1300 && id<=1305 && id!=1302;
    const bool tool=GetParent(h)==g_panel;
    const bool selected=(tab && h==g_nav[activeTab()]) || GetPropW(h,L"UT.Selected");
    const bool primary=h==g_applyAll || (tool && (id==28 || id==47));
    const bool danger=(h==g_restartNvidia);

    COLORREF fill,text,border;
    if(selected && !disabled){
        fill=UiBlend(kUiAccent,kUiCard,hot?23:14);
        text=kUiAccent;border=UiBlend(kUiAccent,kUiCard,65);
    } else if(primary) {
        fill=disabled?UiBlend(g_uiAccentFill,kUiCard,30)
            :(down?UiBlend(g_uiAccentFill,RGB(0,0,0),80)
            :(hot?UiBlend(g_uiAccentFill,RGB(255,255,255),90):g_uiAccentFill));
        text=disabled?kUiTextMuted:g_uiAccentForeground;
        border=fill;
    } else if(h==g_restore && !disabled){
        fill=UiBlend(kUiWarning,kUiCard,hot?30:12);text=kUiWarning;border=kUiWarning;
    } else if(danger) {
        fill=down?UiBlend(kUiDanger,kUiCardInset,40)
            :(hot?UiBlend(kUiDanger,kUiCardInset,24):kUiCardInset);
        text=disabled?kUiTextMuted:UiBlend(kUiDanger,RGB(255,255,255),82);
        border=UiBlend(kUiDanger,kUiCardInset,55);
    } else {
        fill=down?kUiBorder:(hot?UiBlend(kUiBorder,kUiCardInset,65):kUiCardInset);
        text=disabled?kUiTextMuted:kUiText;
        border=hot?kUiBorder:kUiBorderSoft;
    }
    if(focused&&!disabled)border=kUiAccent;

    HDC dc=dis->hDC;
    RECT rc=dis->rcItem;
    /*
        RoundRect only fills inside the arc, so the four corner pixels would keep
        the stock BUTTON class background (the light corner the user sees). The
        parent card surface is painted over the whole control first, so the
        corners blend into the card and the rounding actually reads.
    */
    FillRect(dc,&rc,tab || h==g_refresh || h==g_applyAll?g_uiBackground:g_uiCard);
    HBRUSH br=CreateSolidBrush(fill);
    HPEN pen=CreatePen(PS_SOLID,1,border);
    HGDIOBJ ob=SelectObject(dc,br),op=SelectObject(dc,pen);
    const int radius=UiScale(kUiRadiusButton);
    RoundRect(dc,rc.left,rc.top,rc.right,rc.bottom,radius,radius);
    SelectObject(dc,ob);SelectObject(dc,op);
    DeleteObject(br);DeleteObject(pen);

    const bool pending=(id==1300 || id==1301)?g_drafts[id-1300]:
        (id==1302 || id==1305) && g_drafts[2];
    if(pending && !disabled){
        const int x=rc.right-UiScale(10),y=UiScale(9),radiusDot=UiScale(3);
        const int saved=SaveDC(dc);
        SelectObject(dc,GetStockObject(DC_BRUSH));SelectObject(dc,GetStockObject(NULL_PEN));
        SetDCBrushColor(dc,kUiWarning);
        Ellipse(dc,x-radiusDot,y-radiusDot,x+radiusDot,y+radiusDot);
        RestoreDC(dc,saved);
    }
    wchar_t label[128]{};
    GetWindowTextW(h,label,128);
    SetBkMode(dc,TRANSPARENT);
    SetTextColor(dc,text);
    HGDIOBJ of=SelectObject(dc,(id>=1210 && id<=1213) || (tool && rc.right<=UiScale(135))?g_uiCaptionFont:g_uiFont);
    RECT tr=rc;tr.left+=UiScale(8);tr.right-=UiScale(8);
    DrawTextW(dc,label,-1,&tr,DT_CENTER|DT_VCENTER|DT_SINGLELINE|DT_END_ELLIPSIS);
    SelectObject(dc,of);
}

/*
    Win11 drop-down chrome.
    ----------------
    The stock combo paints a square, light field whose corners cannot be rounded
    from outside, so both lists are created as CBS_OWNERDRAWFIXED and drawn here:
    a filled rounded selection field with a chevron, and an accent-tinted rounded
    highlight for the current row of the dropped list.
*/
static void UiDrawComboItem(const DRAWITEMSTRUCT* dis) {
    if(!dis||dis->CtlType!=ODT_COMBOBOX)return;
    HDC dc=dis->hDC;
    RECT rc=dis->rcItem;
    const bool field=(dis->itemState & ODS_COMBOBOXEDIT)!=0 || dis->itemID==(UINT)-1;
    const bool disabled=(dis->itemState&ODS_DISABLED)!=0;
    const bool current=!field&&((dis->itemState&ODS_SELECTED)!=0);
    wchar_t text[256]{};
    if(dis->itemID==(UINT)-1 || SendMessageW(dis->hwndItem,CB_GETLBTEXTLEN,(WPARAM)dis->itemID,0)>=256) text[0]=0;
    else if(SendMessageW(dis->hwndItem,CB_GETLBTEXT,(WPARAM)dis->itemID,(LPARAM)text)==CB_ERR) text[0]=0;

    if(field) {
        /* Same trick as the push buttons: the corners outside the arc must be
           painted with the card surface or the stock light corner shows. The
           whole client area is filled because the control window also covers the
           collapsed drop-down area. */
        RECT full{};
        GetClientRect(dis->hwndItem,&full);
        FillRect(dc,&full,(dis->hwndItem==g_language || dis->hwndItem==g_adapter)?g_uiBackground:g_uiCard);
        HBRUSH fill=CreateSolidBrush(disabled?kUiCard:kUiCardInset);
        HPEN pen=CreatePen(PS_SOLID,1,disabled?kUiBorderSoft:GetFocus()==dis->hwndItem?kUiAccent:kUiBorder);
        HGDIOBJ ob=SelectObject(dc,fill),op=SelectObject(dc,pen);
        const int radius=UiScale(kUiRadiusButton);
        RoundRect(dc,rc.left,rc.top,rc.right,rc.bottom,radius,radius);
        SelectObject(dc,ob);SelectObject(dc,op);
        DeleteObject(fill);DeleteObject(pen);

        const int chevronX=rc.right-UiScale(18),chevronY=(rc.top+rc.bottom)/2;
        const int chevronW=UiScale(5),chevronH=UiScale(3);
        HPEN chevron=CreatePen(PS_SOLID,UiScale(2),disabled?kUiTextMuted:kUiTextDim);
        HGDIOBJ oldChevron=SelectObject(dc,chevron);
        MoveToEx(dc,chevronX-chevronW,chevronY-chevronH,nullptr);
        LineTo(dc,chevronX,chevronY+chevronH);
        LineTo(dc,chevronX+chevronW,chevronY-chevronH);
        SelectObject(dc,oldChevron);DeleteObject(chevron);

        RECT tr=rc;
        tr.left+=UiScale(12);tr.right=chevronX-chevronW-UiScale(8);
        SetBkMode(dc,TRANSPARENT);
        SetTextColor(dc,disabled?kUiTextMuted:kUiText);
        HGDIOBJ of=SelectObject(dc,g_uiFont);
        DrawTextW(dc,text,-1,&tr,DT_LEFT|DT_VCENTER|DT_SINGLELINE|DT_END_ELLIPSIS);
        SelectObject(dc,of);
        return;
    }

    FillRect(dc,&rc,g_uiCard);
    if(current) {
        RECT bar=rc;
        bar.left+=UiScale(4);bar.right-=UiScale(4);
        bar.top+=UiScale(2);bar.bottom-=UiScale(2);
        HBRUSH highlight=CreateSolidBrush(UiBlend(g_uiAccentFill,kUiCard,26));
        HPEN edge=CreatePen(PS_SOLID,1,UiBlend(g_uiAccentFill,kUiCard,55));
        HGDIOBJ ob=SelectObject(dc,highlight),op=SelectObject(dc,edge);
        const int radius=UiScale(6);
        RoundRect(dc,bar.left,bar.top,bar.right,bar.bottom,radius,radius);
        SelectObject(dc,ob);SelectObject(dc,op);
        DeleteObject(highlight);DeleteObject(edge);
    }
    RECT tr=rc;tr.left+=UiScale(12);tr.right-=UiScale(12);
    SetBkMode(dc,TRANSPARENT);
    SetTextColor(dc,current?kUiText:kUiTextDim);
    HGDIOBJ of=SelectObject(dc,g_uiFont);
    DrawTextW(dc,text,-1,&tr,DT_LEFT|DT_VCENTER|DT_SINGLELINE|DT_END_ELLIPSIS);
    SelectObject(dc,of);
}

// Own the whole collapsed field, including the arrow. Windows still handles
// selection, keyboard navigation, focus and the accessible popup list.
static LRESULT CALLBACK UiComboProc(HWND h,UINT msg,WPARAM wp,LPARAM lp,UINT_PTR id,DWORD_PTR) {
    if(msg==WM_PAINT||msg==WM_PRINTCLIENT||msg==WM_PRINT) {
        PAINTSTRUCT ps{};
        DRAWITEMSTRUCT item{};
        item.hDC=msg==WM_PAINT?BeginPaint(h,&ps):reinterpret_cast<HDC>(wp);
        item.hwndItem=h; item.CtlType=ODT_COMBOBOX;
        item.itemID=(UINT)SendMessageW(h,CB_GETCURSEL,0,0);
        item.itemState=ODS_COMBOBOXEDIT|(IsWindowEnabled(h)?0:ODS_DISABLED);
        GetClientRect(h,&item.rcItem);
        UiDrawComboItem(&item);
        if(msg==WM_PAINT)EndPaint(h,&ps);
        return 0;
    }
    if(msg==WM_NCDESTROY)RemoveWindowSubclass(h,UiComboProc,id);
    LRESULT result=DefSubclassProc(h,msg,wp,lp);
    if(msg==CB_SETCURSEL||msg==WM_SETFOCUS||msg==WM_KILLFOCUS||msg==WM_ENABLE||
        msg==WM_LBUTTONDOWN||msg==WM_LBUTTONUP||msg==WM_KEYDOWN)InvalidateRect(h,nullptr,FALSE);
    return result;
}

/* Ownerdraw combo rows must follow the font/DPI scale, so the measured heights
   are re-applied whenever the fonts are rebuilt. */
static void UiComboMetrics() {
    if(g_combo) {
        SendMessageW(g_combo,CB_SETITEMHEIGHT,(WPARAM)-1,UiScale(30));
        SendMessageW(g_combo,CB_SETITEMHEIGHT,0,UiScale(30));
    }
    if(g_language) {
        SendMessageW(g_language,CB_SETITEMHEIGHT,(WPARAM)-1,UiScale(28));
        SendMessageW(g_language,CB_SETITEMHEIGHT,0,UiScale(28));
    }
}

static void UiDraft(int tab,bool pending){
    if(g_drafts[tab]==pending)return;
    g_drafts[tab]=pending;
    if(g_nav[tab])InvalidateRect(g_nav[tab],nullptr,FALSE);
    if(tab==2 && g_nav[5])InvalidateRect(g_nav[5],nullptr,FALSE);
}
static void UiSelected(HWND h,bool selected){
    if(!h || (GetPropW(h,L"UT.Selected")!=nullptr)==selected)return;
    if(selected)SetPropW(h,L"UT.Selected",reinterpret_cast<HANDLE>(1));
    else RemovePropW(h,L"UT.Selected");
    InvalidateRect(h,nullptr,FALSE);
}
static void UiLayout(HWND hwnd) {
    RECT r{};GetClientRect(hwnd,&r);
    const int w=MulDiv(r.right,96,g_uiDpi), height=MulDiv(r.bottom,96,g_uiDpi);
    if(!g_title || w<600 || height<450) return;
    g_uiCardCount=0;
    const int m=22,gap=14,inner=w-2*m;
    const int langX=w-m-148;
    UiPlace(g_title,m+54,12,310,34);
    UiPlace(g_subtitle,m+55,47,inner/2-72,21);
    if(g_adapter){
        SendMessageW(g_adapter,CB_SETITEMHEIGHT,(WPARAM)-1,UiScale(25));
        SendMessageW(g_adapter,CB_SETITEMHEIGHT,0,UiScale(30));
        SendMessageW(g_adapter,CB_SETDROPPEDWIDTH,UiScale(440),0);
        UiPlace(g_adapter,m+54,44,inner/2-69,248);
    }
    UiPlace(g_language,langX,24,148,220);
    const int pillX=m+inner/2;
    g_uiStatePill={pillX,21,langX-pillX-14,38,false};
    UiPlace(g_state,pillX+34,22,g_uiStatePill.w-48,36);

    const bool home=g_page==0,clocks=g_page==1,system=g_page==5;
    auto display=[](HWND h,bool on){
        if(h && ((GetWindowLongPtrW(h,GWL_STYLE)&WS_VISIBLE)!=0)!=on)ShowWindow(h,on?SW_SHOWNA:SW_HIDE);
    };
    display(g_adapter,g_pickGpu && !g_legacyMode);
    display(g_subtitle,!g_pickGpu || g_legacyMode);
    const int nav=inner-268;
    SetWindowTextW(g_refresh,UiIsChinese()?L"刷新":UiIsRussian()?L"Обновить":L"Refresh");
    const int count=int(_countof(mainPages));
    for(int slot=0;slot<count;++slot){
        const unsigned i=mainPages[slot];
        HWND item=g_nav[i];
        UiPlace(item,m+slot*nav/count,78,(slot+1)*nav/count-slot*nav/count-8,36);
        EnableWindow(item,!g_legacyMode || i<2 || i==5);
    }
    display(g_nav[2],system && !g_legacyMode);
    SetWindowTextW(g_nav[5],UiIsChinese()?(g_page==2?L"‹ 系统诊断":L"系统诊断"):
        UiIsRussian()?(g_page==2?L"‹ Диагностика":L"Диагностика"):(g_page==2?L"‹ Diagnostics":L"Diagnostics"));
    display(g_applyAll,true);
    UiPlace(g_applyAll,w-m-138,78,138,36);
    UiPlace(g_refresh,m+nav+2,78,113,36);
    display(g_refresh,true);
    for(HWND c:{g_label,g_combo,g_restore,g_hint,g_note,g_limits,g_sampleTitle})display(c,home);
    for(HWND c:{g_tuneTitle,g_tuningInfo,g_tuneReset,g_tuneNote,g_discard,g_ocSlider[0],g_ocSlider[1],
                g_ocCurrent[0],g_ocCurrent[1],g_advanced,g_advHelp})display(c,clocks);
    display(g_curveLink,clocks && !g_legacyMode && g_curveMode);
    display(g_curveToggle,clocks && !g_legacyMode);

    for(HWND c:{g_wSlider,g_quick[0],g_quick[1],g_quick[2],g_quick[3],g_step[0],g_step[1]})display(c,home && (g_customView || g_direct));
    for(HWND c:{g_wEdit,g_platformLabel,g_platformEdit,g_platformNote,g_platformSlider,g_platformUnit,g_platformStep[0],g_platformStep[1],
                g_guardLabel[0],g_guardLabel[1],g_guardEdit[0],g_guardEdit[1],g_guardTitle,g_guardHelp})display(c,home && g_customView);
    display(g_wUnit,home && (g_customView || g_direct));display(g_nvEdit,home && g_direct);
    display(g_details,system && g_legacyMode);
    for(HWND c:{g_status,g_restart,g_restartNvidia,g_driverHelp})display(c,system);
    display(g_exportHardware,system && !g_legacyMode);
    for(int i=0;i<3;i++)for(HWND c:{g_summaryLabel[i],g_summaryValue[i],g_summaryHint[i]})display(c,home);
    CpuUi::layout(g_page==2,m,inner,height);
    const bool tools=g_page==3 || g_page==4;
    if(g_panel && !g_popup){
        UiPlace(g_panel,(w-800)/2,126,800,516);
        display(g_panel,tools);
    }
    display(g_footer,!tools || height>=684);display(g_trayHint,!tools || height>=684);
    UiPlace(g_footer,m+1,height-30,inner/2,22);
    UiPlace(g_trayHint,m+inner/2,height-30,inner-inner/2,22);
    const int top=128;
    if(system){
        UiAddCard(m,top,inner,height-top-44);
        UiPlace(g_details,m+18,top+17,inner-672,28);
        UiPlace(g_nav[2],m+18,top+12,inner-668,36);
        UiPlace(g_exportHardware,w-m-640,top+12,148,36);
        UiPlace(g_driverHelp,w-m-482,top+12,122,36);
        UiPlace(g_restart,w-m-350,top+12,158,36);
        UiPlace(g_restartNvidia,w-m-182,top+12,164,36);
        UiAddCard(m+14,top+62,inner-28,height-top-120,true);
        UiPlace(g_status,m+26,top+72,inner-52,height-top-140);
    }
    const int metricsH=102;
    if(home)for(int i=0;i<3;++i){
        const int x=m+i*(inner+gap)/3,cw=m+(i+1)*(inner+gap)/3-gap-x;
        UiAddCard(x,top,cw,metricsH);
        UiPlace(g_summaryLabel[i],x+18,top+11,cw-68,20);
        UiPlace(g_summaryValue[i],x+17,top+30,cw-36,40);
        UiPlace(g_summaryHint[i],x+18,top+73,cw-36,21);
    }
    const int left=(inner-gap)*54/100,px=m+20,pw=left-40,half=(pw-10)/2;
    const int tx=m+left+gap,tw=inner-left-gap;
    auto inputBox=[](HWND box,int x,int y,int width,int suffix=0){
        UiAddCard(x,y,width,34,true,box);
        UiPlace(box,x+6,y+6,width-12-suffix,22);
    };
    if(home){
        const int y=top+metricsH+gap,h=height-y-44;
        UiAddCard(m,y,left,h);
        UiPlace(g_label,px,y+16,pw,26);
        UiPlace(g_combo,px,y+52,pw,310);
        SendMessageW(g_combo,CB_SETDROPPEDWIDTH,UiScale(440),0);
        auto wattsRow=[&](int dy,HWND slider,HWND* step,HWND edit,HWND unit){
            const int bx=px+pw-168;
            UiPlace(slider,px,y+dy+4,pw-245,30);
            UiPlace(step[0],bx-70,y+dy,64,34);
            inputBox(edit,bx,y+dy,98,21);
            UiPlace(unit,bx+74,y+dy+8,18,20);
            UiPlace(step[1],bx+104,y+dy,64,34);
        };
        if(g_customView || g_direct){
            for(int i=0;i<4;++i){
                int a=i*(pw+8)/4,b=(i+1)*(pw+8)/4;
                UiPlace(g_quick[i],px+a,y+101,b-a-8,34);
            }
            wattsRow(150,g_wSlider,g_step,g_direct?g_nvEdit:g_wEdit,g_wUnit);
        }
        UiPlace(g_hint,px,y+(g_customView || g_direct?187:108),pw,42);
        if(g_customView){
            UiPlace(g_platformLabel,px,y+230,pw,21);
            wattsRow(252,g_platformSlider,g_platformStep,g_platformEdit,g_platformUnit);
            UiPlace(g_platformNote,px,y+291,pw,20);
        }
        UiPlace(g_restore,px,y+h-56,pw,38);
        const int x=tx+20,width=tw-40;
        if(g_customView){
            UiAddCard(tx,y,tw,h-124);
            UiPlace(g_guardTitle,x,y+16,width,26);
            for(int i=0;i<2;i++){
                UiPlace(g_guardLabel[i],x,y+57+i*45,width-90,22);
                inputBox(g_guardEdit[i],x+width-80,y+50+i*45,80);
            }
            UiPlace(g_guardHelp,x,y+142,width,40);
            UiPlace(g_limits,x,y+187,width,23);
        }
        const int sy=g_customView?y+h-110:y;
        UiAddCard(tx,sy,tw,g_customView?110:h);
        UiPlace(g_sampleTitle,x,sy+14,width,26);
        UiPlace(g_note,x,sy+48,width,50);
        if(!g_customView)UiPlace(g_limits,x,sy+110,width,40);
    }
    const int body=height-top-44,editor=body-102;
    if(clocks){
        UiAddCard(m,top,left,editor);
        UiPlace(g_tuneTitle,px,top+17,pw-132,26);
        UiPlace(g_tuningInfo,px+pw-132,top+20,132,21);
        UiAddCard(tx,top,tw,editor);
        UiPlace(g_advanced,tx+20,top+17,tw-40,26);
        UiPlace(g_advHelp,tx+20,top+editor-73,tw-40,53);
        if(!g_legacyMode){
            UiPlace(g_curveToggle,px,top+editor-58,g_curveMode?half:pw,36);
            UiPlace(g_curveLink,px+half+10,top+editor-58,pw-half-10,36);
        }
        const int bar=top+editor+gap;
        UiAddCard(m,bar,inner,88);
        UiPlace(g_tuneNote,px,bar+23,inner-350,49);
        UiPlace(g_discard,w-m-304,bar+24,128,40);
        UiPlace(g_tuneReset,w-m-166,bar+24,146,40);
    }
    int index=0;
    for(int i=0;i<6;i++){
        const bool visible=clocks && (i<2 || OffsetSupported(i));
        for(HWND c:{g_tuneLabel[i],g_tuneEdit[i],g_tuneRange[i]})display(c,visible);
        if(!visible)continue;
        if(i<2){
            const int cy=top+65+i*(editor-130)/2;
            UiPlace(g_tuneLabel[i],px,cy,pw-148,20);
            UiPlace(g_ocCurrent[i],px,cy+26,pw-140,21);
            inputBox(g_tuneEdit[i],px+pw-128,cy+4,128);
            UiPlace(g_ocSlider[i],px,cy+52,pw,30);
            UiPlace(g_tuneRange[i],px,cy+84,pw,22);
        }else{
            const int cy=top+58+index++*(editor-135)/4;
            UiPlace(g_tuneLabel[i],tx+20,cy,tw-162,20);
            UiPlace(g_tuneRange[i],tx+20,cy+23,tw-162,21);
            inputBox(g_tuneEdit[i],tx+tw-136,cy+2,116);
        }
    }
}
static std::wstring UiWatts(ULONG mw) {
    if(mw==0xffffffffu)return L"N/A";
    std::wstringstream text;text<<std::fixed<<std::setprecision(1)<<(mw/1000.0)<<L" W";return text.str();
}
static void UiSelection() {
    LRESULT index=SendMessageW(g_combo,CB_GETCURSEL,0,0);
    std::wstring text=L"N/A";
    if(index>=0 && static_cast<size_t>(index)<g_targets.size()) {
        ULONG watts=g_targets[static_cast<size_t>(index)];
        text=watts==kXmgCoherent250Sentinel ? L"250 W" : watts?std::to_wstring(watts)+L" W":L"OEM";
    }
    UiSetText(g_summaryValue[2],text.c_str());
}
static void UiSummary(ULONG current,ULONG baseline,ULONG state) {
    UiSetText(g_summaryValue[0],UiWatts(current).c_str());
    UiSetText(g_summaryValue[1],UiWatts(baseline).c_str());
    UiSetText(g_subtitle,g_gpuName.c_str());UiSelection();
    UiSetStateColor((state==NvpwrStateApplied || state==NvpwrStateStockBaseline)?kUiSuccess:kUiWarning);
    InvalidateRect(g_state,nullptr,TRUE);
    HWND parent=GetParent(g_state);
    if(parent && g_uiStatePill.w) {
        RECT pill{UiScale(g_uiStatePill.x),UiScale(g_uiStatePill.y),
                  UiScale(g_uiStatePill.x+g_uiStatePill.w),UiScale(g_uiStatePill.y+g_uiStatePill.h)};
        InvalidateRect(parent,&pill,FALSE);
    }
}
static std::vector<std::wstring> g_uiComboEnglish;
static LRESULT UiComboMessage(HWND control,UINT message,WPARAM wp,LPARAM lp) {
    if(message==CB_RESETCONTENT)g_uiComboEnglish.clear();
    if(message==CB_ADDSTRING) {
        std::wstring original=reinterpret_cast<const wchar_t*>(lp);
        g_uiComboEnglish.push_back(original);
        std::wstring display=UiTranslate(original);
        return SendMessageW(control,message,wp,reinterpret_cast<LPARAM>(display.c_str()));
    }
    return SendMessageW(control,message,wp,lp);
}
static void UiTargets() {
    LRESULT selected=SendMessageW(g_combo,CB_GETCURSEL,0,0);
    SendMessageW(g_combo,CB_RESETCONTENT,0,0);
    for(const auto& item:g_uiComboEnglish) {
        std::wstring text=UiTranslate(item);SendMessageW(g_combo,CB_ADDSTRING,0,reinterpret_cast<LPARAM>(text.c_str()));
    }
    SendMessageW(g_combo,CB_SETCURSEL,selected,0);
}
static void UiLanguageChanged(HWND hwnd) {
    const LRESULT sel=SendMessageW(g_language,CB_GETCURSEL,0,0);
    g_uiLanguage=(sel>=0 && sel<=2)?(int)sel:0;
    /* Chinese needs a CJK-capable face, so rebuild the fonts on a switch. */
    UiCreateFonts();
    UiApplyFonts();
    for(const auto& item:g_uiText) if(IsWindow(item.first))SetWindowTextW(item.first,UiTranslate(item.second).c_str());
    UiTargets();
    UiLayout(hwnd);
    SetWindowTextW(hwnd,UiIsChinese()?L"Unified Tuner 4.6.3 — 统一 RTX 调优器":L"Unified Tuner 4.6.3");
    std::wstring path=UiSettingsPath();if(!path.empty())WritePrivateProfileStringW(L"Interface",L"Language",std::to_wstring(g_uiLanguage).c_str(),path.c_str());
    InvalidateRect(hwnd,nullptr,TRUE);
}
static void UiDestroy() {
    if(g_uiFont)DeleteObject(g_uiFont);
    if(g_uiHeadingFont)DeleteObject(g_uiHeadingFont);
    if(g_uiStateFont)DeleteObject(g_uiStateFont);
    if(g_uiMetricFont)DeleteObject(g_uiMetricFont);
    if(g_uiCaptionFont)DeleteObject(g_uiCaptionFont);
    if(g_uiMonoFont)DeleteObject(g_uiMonoFont);
    if(g_uiBackground)DeleteObject(g_uiBackground);
    if(g_uiCard)DeleteObject(g_uiCard);
    if(g_uiCardInset)DeleteObject(g_uiCardInset);
    if(g_uiStateBrush)DeleteObject(g_uiStateBrush);
}
