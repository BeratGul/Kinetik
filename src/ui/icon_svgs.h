#pragma once

#include "ui/ui_assets.h"

namespace kinetik::ui {

// Kinetik's SVG icon set. Every icon is authored on an 18x18 grid and wrapped in
//   <svg viewBox="0 0 18 18" fill="#fff"> ... </svg>
// White shapes take the tint passed to DrawUiIcon; the few coloured icons are drawn with a white tint.
struct IconSvg {
    UiIcon id;
    const char* body;
};

#define KSVG_LINE(w) "fill='none' stroke='#fff' stroke-width='" w "'"
#define KSVG_LINE_R(w) KSVG_LINE(w) " stroke-linecap='round' stroke-linejoin='round'"
#define KSVG_SPEAKER "<path d='M1 6.2h3.5L9 2.3v13.4l-4.5-3.9H1z'/>"
#define KSVG_FOLDER "<path d='M1.5 3.2h5.4l1.5 1.8h8.1v10h-15z'/>"
#define KSVG_BRACE_L(x) "<path transform='translate(" x " 0)' " KSVG_LINE("1.5") " d='M3.6 2.2C1.9 2.2 1.6 3 1.6 4.3v2.4C1.6 8.1 1 9 0 9c1 0 1.6.9 1.6 2.3v2.4c0 1.3.3 2.1 2 2.1'/>"
#define KSVG_BRACE_R(x) "<path transform='translate(" x " 0)' " KSVG_LINE("1.5") " d='M0 2.2c1.7 0 2 .8 2 2.1v2.4C2 8.1 2.6 9 3.6 9 2.6 9 2 9.900 2 11.300v2.4c0 1.3-.3 2.1-2 2.1'/>"
#define KSVG_FX "<path " KSVG_LINE_R("1.3") " d='M9.200 3.500C7.500 2.900 6.500 3.600 6.100 5.500L4.400 13.600C4.100 15 3.400 15.500 2 15.200M3.400 7.300H8.400M9.800 7.500C11.400 7.100 11.800 7.900 12.300 9.900 12.900 12.400 13.300 13.300 15.300 12.800M15.800 7.700C13.400 7.100 12.200 12.300 9.200 12.700'/>"
#define KSVG_STOPWATCH "<circle cx='9' cy='10.300' r='5.600' " KSVG_LINE("1.4") "/><path d='M7 1.500h4v1.600H7z'/><path " KSVG_LINE("1.3") " d='M9 3v2M13.300 5.300l1.200-1.200'/>"
#define KSVG_FILM(c) "<path fill='" c "' fill-rule='evenodd' d='M2 2h14v14H2zM3.200 3.400v1.700h1.400V3.400zM3.200 6.600v1.700h1.400V6.600zM3.200 9.800v1.700h1.400V9.800zM3.200 13v1.700h1.400V13zM13.400 3.400v1.700h1.400V3.400zM13.400 6.600v1.700h1.400V6.600zM13.400 9.800v1.700h1.400V9.800zM13.400 13v1.700h1.400V13zM5.900 8.300h6.200v1.400H5.900z'/>"

inline constexpr IconSvg kIconSvgs[] = {
    // ---------- Header bar ----------
    { UiIcon::Home, "<path d='M9 1.300.8 9.200h2.400V16.500h4.200v-5h3.200v5h4.200V9.200h2.400z'/>" },
    { UiIcon::QuickExport, "<path " KSVG_LINE("1.900") " d='M6 6.400H1.900v9.700h14.200V6.400H12M9 11.500V3.600'/><path d='M9 .6 5.600 5h6.800z'/>" },
    { UiIcon::Workspaces, "<path d='M1 2.400h10v2.700H1zM1 7.700h7v2.700H1zM1 13h11v2.700H1z'/><path fill-opacity='.45' d='M11 2.400h6v2.700h-6zM8 7.700h9v2.700H8zM12 13h5v2.700h-5z'/>" },
    { UiIcon::Flask, "<path d='M5.600.8h6.800v1.900H5.600z'/><path " KSVG_LINE("1.500") " d='M7.200 2.300v4.800L2.300 16.200h13.400L10.800 7.100V2.300'/><path d='M5.300 10.900 11.700 8.900l4 7.300H2.300z'/>" },
    { UiIcon::Feedback, "<path fill-rule='evenodd' d='M2 1.800h14a1.200 1.200 0 0 1 1.200 1.200v9a1.200 1.200 0 0 1-1.200 1.200H8.600L4.200 17.400V13.200H2A1.200 1.200 0 0 1 .8 12V3A1.200 1.200 0 0 1 2 1.800zM3.700 6.200v2.600h2.600V6.200zM7.700 6.200v2.600h2.600V6.200zM11.700 6.200v2.600h2.600V6.200z'/>" },
    { UiIcon::Help, "<path fill-rule='evenodd' d='M1.900 3h8L7.300 6.700l-.6 4.100 4.100-.8 4.700-3.300v5.600a1.200 1.200 0 0 1-1.200 1.200H8.300l-4.200 4V13.500H1.900A1.200 1.200 0 0 1 .7 12.300V4.200A1.200 1.200 0 0 1 1.900 3z'/><path " KSVG_LINE("1.500") " d='M9.200 8.600 15.600 2.600'/><path d='M12 1h5.200v5.200z'/>" },
    { UiIcon::Search, "<circle cx='7.300' cy='7.300' r='4.900' " KSVG_LINE("1.700") "/><path " KSVG_LINE_R("2.100") " d='M11.200 11.200 15.800 15.800'/>" },
    { UiIcon::SearchSparkle, "<path " KSVG_LINE("1.500") " d='M8.800 2.900A5.300 5.300 0 1 0 12.600 8.800'/><path " KSVG_LINE_R("2.200") " d='M11.300 12 14.900 16.200'/><path d='M13.500.6l1 2.500 2.500 1-2.500 1-1 2.500-1-2.500-2.500-1 2.500-1z'/>" },
    { UiIcon::Speaker, KSVG_SPEAKER "<path " KSVG_LINE_R("1.300") " d='M11.400 6.100a4.300 4.300 0 0 1 0 5.800M13.900 4a7.400 7.400 0 0 1 0 10'/>" },
    { UiIcon::Fullscreen, "<path d='M10.500 1.200h6.300v6.300l-2.200-2.200-2.900 2.900-1.900-1.900 2.900-2.900zM7.500 16.800H1.200v-6.300l2.200 2.200 2.900-2.900 1.900 1.900-2.900 2.900z'/>" },
    { UiIcon::CheckCircle, "<circle cx='9' cy='9' r='7' " KSVG_LINE("1.500") "/><path " KSVG_LINE_R("1.700") " d='M5.600 9.300l2.400 2.400 4.400-5'/>" },

    // ---------- Tools rail ----------
    { UiIcon::ToolSelect, "<path d='M4.600 1.600v14.600l4.300-4.200h6.300z'/>" },
    { UiIcon::ToolTrackSelect, "<path d='M1 3.500h1.700v1.700H1zM4 3.500h1.700v1.700H4zM7 3.500h1.700v1.700H7zM1 6.600h1.700v1.700H1zM1 9.700h1.700v1.700H1zM1 12.800h1.700v1.700H1zM4 12.800h1.700v1.700H4zM7 12.800h1.700v1.700H7zM4.500 8.100h7.300V5.300L17 9l-5.200 3.700V9.900H4.500z'/>" },
    { UiIcon::ToolRipple, "<path d='M8.200 2h1.600v14H8.200zM6.900 5.300v7.400L.8 9zM11.100 5.300v7.400L17.200 9z'/>" },
    { UiIcon::ToolRolling, "<path d='M6.500 2h1.600v14H6.500zM9.900 2h1.600v14H9.900zM5.200 5.800v6.400L.5 9zM12.800 5.800v6.400L17.500 9z'/>" },
    { UiIcon::ToolRateStretch, "<path d='M1 2.500h1.600v13H1zM15.400 2.500H17v13h-1.600zM8 5.600v6.800L3.600 9zM10 5.600v6.800L14.400 9z'/><path d='M5.500 14h1.600v1.600H5.500zM8.200 14h1.600v1.600H8.200zM10.900 14h1.600v1.600h-1.600z'/>" },
    { UiIcon::ToolRazor, "<g transform='rotate(45 9 9)'><path fill-rule='evenodd' d='M1.600 5h14.800v8H1.600zM4.400 8.300v1.400h1.900v.9h1.100v-.9h3.200v.9h1.100v-.9h1.900V8.300h-1.900v-.9h-1.100v.9H7.400v-.9H6.300v.9z'/></g>" },
    { UiIcon::ToolSlip, "<path d='M.6 2.400h1.700v13.200H.6zM15.700 2.400h1.700v13.200h-1.700zM7.100 5.700v2.500h3.800V5.700L14.700 9l-3.800 3.300V9.800H7.100v2.500L3.300 9z'/>" },
    { UiIcon::ToolPen, "<g transform='rotate(45 9 9)'><path d='M6 .2h6v3.300H6z'/><path fill-rule='evenodd' d='M5.600 4.500h6.800l1.500 5.300L9.600 18.200V12.300a1.500 1.500 0 1 0-1.200 0v5.900L4.100 9.800z'/></g>" },
    { UiIcon::ToolShape, "<path fill-opacity='.24' d='M2 3.500h14v11H2z'/><path " KSVG_LINE("1.500") " d='M1.900 3.400h14.200v11.200H1.900z'/>" },
    { UiIcon::ToolObjectMask, "<path d='M2 1.800h1.600v1.600H2zM5 1.800h1.600v1.600H5zM8 1.800h1.600v1.600H8zM11 1.800h1.600v1.600H11zM14 1.800h1.600v1.600H14zM2 4.800h1.600v1.600H2zM2 7.800h1.600v1.600H2zM2 10.800h1.600v1.600H2zM2 13.800h1.600v1.600H2zM5 13.800h1.600v1.600H5zM14 4.800h1.600v1.600H14z'/><path d='M5.200 5h7.200v3.300L8.600 6.900v5H5.200z'/><path d='M9.800 8.500v8.800l2.500-2.300h4z'/>" },
    { UiIcon::ToolHand, "<path " KSVG_LINE_R("2") " d='M6 9.500V4M8.700 9V2.300M11.400 9V3.100M14 10V5.200'/><path d='M5 8.600h10v2.900c0 3-1.900 5.100-4.900 5.100-2.200 0-3.600-.9-4.700-2.700L1.700 9.700c-.7-1.200.9-2.300 1.900-1.300L5 9.900z'/>" },
    { UiIcon::ToolType, "<path d='M2 2h14v4.300h-1.400L14 4H10.200v10.500l2.200.5v1H5.600v-1l2.200-.5V4H4l-.6 2.300H2z'/>" },
    { UiIcon::ToolZoom, "<circle cx='7.500' cy='7.500' r='5' " KSVG_LINE("1.700") "/><path " KSVG_LINE_R("2.200") " d='M11.500 11.500l4.300 4.300'/><path " KSVG_LINE("1.300") " d='M5.200 7.500h4.600M7.500 5.200v4.600'/>" },
    { UiIcon::ToolGenerate, "<path " KSVG_LINE_R("1.700") " d='M9 5.600V4M9 12.400V14M5.600 9H4M12.400 9H14M6.600 6.600 5.500 5.500M11.400 11.400l1.100 1.100M11.400 6.600l1.100-1.100M6.600 11.400l-1.100 1.100'/><circle cx='9' cy='1.500' r='.9'/><circle cx='9' cy='16.500' r='.9'/><circle cx='1.500' cy='9' r='.9'/><circle cx='16.500' cy='9' r='.9'/><circle cx='3.700' cy='3.700' r='.9'/><circle cx='14.300' cy='14.300' r='.9'/><circle cx='14.300' cy='3.700' r='.9'/><circle cx='3.700' cy='14.300' r='.9'/>" },
    { UiIcon::ToolFlyout, "<path d='M18 0v18H0z'/>" },

    // ---------- Timeline toolbar & track headers ----------
    { UiIcon::NestSequence, "<path d='M7.900 1.100h1.100v15.700H7.900zM6.200 1.100h4.500v1.400H6.200zM3.400 4.500h3.200v1.700H3.400zM.9 7.900h5.700v1.700H.9zM4.600 11.300h2v1.700h-2zM10.300 4.500h5v1.700h-5zM10.300 7.900h2.500v1.700h-2.500zM10.300 11.300h6.400v1.700h-6.400z'/>" },
    { UiIcon::Snap, "<path d='M3.300 11.700V8.300a5.700 5.700 0 0 1 11.400 0v3.400h-3.500V8.300a2.200 2.200 0 0 0-4.400 0v3.400z'/><path fill-opacity='.6' d='M3.300 12.700h3.500v2.600H3.300zM11.200 12.700h3.500v2.600h-3.500z'/>" },
    { UiIcon::LinkedSelection, "<path d='M.8 2.300h4.300v4.500H.8zM.8 11.200h4.300v4.500H.8z'/><path fill-opacity='.7' d='M.8 8h2v2h-2z'/><path d='M7.700 2.300h9.500v6.200z'/><path d='M6.400 3.500v13.300l3.900-3.700h5.900z'/>" },
    { UiIcon::CaptionTracks, "<path d='M8.200.8h1.600v16.400H8.200zM7 .8h4v1.700H7z'/><path d='M.6 5.200h6.500v3H.6zM10.900 5.200h6.500v3h-6.500z'/><path fill-opacity='.55' d='M.6 9.600h6.500v1.700H.6zM10.900 9.600h6.500v1.700h-6.500zM.6 12.700h3v1.700h-3zM4.600 12.700h2.500v1.700H4.600zM10.900 12.700h6.500v1.700h-6.500z'/>" },
    { UiIcon::AddMarker, "<path d='M4.600 2.700h8.800a.8.800 0 0 1 .8.800v7.200L9 15.700l-5.200-5V3.500a.8.800 0 0 1 .8-.8z'/>" },
    { UiIcon::Wrench, "<path d='M6 1a4.700 4.700 0 0 0-1.700.3L6.900 3.900 6.300 6.300 3.900 6.900 1.300 4.300A4.700 4.700 0 0 0 7.600 10.200l6.200 6.400a1.900 1.900 0 0 0 2.800-2.700L10.300 7.500A4.700 4.700 0 0 0 6 1z'/>" },
    { UiIcon::Insert, "<path fill-rule='evenodd' d='M4.800 2h8.400v8.600H4.800zM8.100 3.500v2H6.400L9 8.600l2.600-3.100H9.900v-2z'/><path d='M.6 11.400h3.900V9.200H.6zM.6 12.300h6.200V16H.6zM11.200 12.300h2.700V16h-2.700zM14.300 9.200h3.100V16h-2.200v-3.900h-.9z'/>" },
    { UiIcon::Overwrite, "<path fill-rule='evenodd' d='M4.800 2h8.400v8.600H4.800zM8.100 3.500v2H6.400L9 8.600l2.600-3.100H9.900v-2z'/><path d='M.6 9.200h3.200v2.600h10.400V9.200h3.200V16H.6z'/>" },
    { UiIcon::Lock, "<path " KSVG_LINE("1.700") " d='M6 8V5.300a3 3 0 0 1 6 0V8'/><path fill-rule='evenodd' d='M3.600 7.800h10.800v8.400H3.600zM8.200 12.400v2h1.600v-2a1.300 1.300 0 1 0-1.600 0z'/>" },
    { UiIcon::Unlock, "<path " KSVG_LINE("1.700") " d='M5.300 8V4.500a3 3 0 0 1 5.900-.8'/><path fill-rule='evenodd' d='M3.600 7.800h10.800v8.400H3.600zM8.200 12.400v2h1.600v-2a1.300 1.300 0 1 0-1.600 0z'/>" },
    { UiIcon::SyncLock, "<path " KSVG_LINE("1.300") " d='M1.700 3.200h8.500v11.600H1.700zM1.700 9h8.500'/><path fill-rule='evenodd' d='M10.200 4.500h6.900v9.200h-6.900zM12.700 6.700a2.300 2.300 0 1 0 0 4.600 2.300 2.300 0 1 0 0-4.600z'/>" },
    { UiIcon::SyncLockOff, "<path stroke-opacity='.45' " KSVG_LINE("1.300") " d='M1.700 3.200h8.500v11.600H1.700zM1.700 9h8.500'/>" },
    { UiIcon::EyeOn, "<path fill-rule='evenodd' d='M9 3.400C4.500 3.400 1.700 6.900.4 9c1.300 2.100 4.100 5.600 8.600 5.600S16.300 11.100 17.600 9C16.300 6.900 13.500 3.400 9 3.400zM12.300 9a3.300 3.300 0 1 1-6.600 0 3.300 3.300 0 1 1 6.600 0z'/>" },
    { UiIcon::EyeOff, "<path fill-opacity='.7' fill-rule='evenodd' d='M9 3.400C4.500 3.400 1.700 6.900.4 9c1.300 2.100 4.100 5.600 8.600 5.600S16.300 11.100 17.600 9C16.300 6.900 13.500 3.400 9 3.400zM12.700 9a3.700 3.700 0 1 1-7.400 0 3.700 3.700 0 1 1 7.400 0z'/><path " KSVG_LINE_R("1.700") " d='M2.800 15.800 15.200 2.200'/>" },
    { UiIcon::Mic, "<path d='M9 .8a3 3 0 0 0-3 3v5a3 3 0 0 0 6 0v-5a3 3 0 0 0-3-3z'/><path " KSVG_LINE("1.300") " d='M3.900 7.500v1.300a5.100 5.100 0 0 0 10.200 0V7.500M9 13.900v2.600M5.600 16.600h6.800'/>" },
    { UiIcon::AudioVol, KSVG_SPEAKER "<path " KSVG_LINE_R("1.300") " d='M11.400 6.100a4.300 4.300 0 0 1 0 5.800'/>" },
    { UiIcon::AudioMute, KSVG_SPEAKER "<path " KSVG_LINE_R("1.500") " d='M11.600 6.700l4.600 4.600M16.200 6.700l-4.600 4.600'/>" },
    { UiIcon::AudioSolo, "<path " KSVG_LINE("1.600") " d='M2.600 11V9a6.400 6.400 0 0 1 12.800 0v2'/><path d='M1.700 10h3.600v6H1.700zM12.700 10h3.600v6h-3.600z'/>" },
    { UiIcon::MixCollapse, "<path d='M1 2.600 8.300 7.400V10.600L1 15.400zM17 2.600 9.700 7.400v3.200L17 15.400z'/>" },
    { UiIcon::TabMenu, "<path d='M2 3.600h14v1.700H2zM2 8.150h14v1.700H2zM2 12.700h14v1.700H2z'/>" },
    { UiIcon::Close, "<path " KSVG_LINE("2") " d='M4 4l10 10M14 4 4 14'/>" },

    // ---------- Monitors ----------
    { UiIcon::MarkIn, KSVG_BRACE_L("7.200") },
    { UiIcon::MarkOut, KSVG_BRACE_R("7.200") },
    { UiIcon::GotoIn, KSVG_BRACE_L("1.400") "<path d='M6 9l5-4.200v3.300h6v1.800h-6v3.300z'/>" },
    { UiIcon::GotoOut, KSVG_BRACE_R("13") "<path d='M12 9 7 4.800v3.300H1v1.800h6v3.300z'/>" },
    { UiIcon::GlobalFxMute, KSVG_FX },
    { UiIcon::StepBack, "<path d='M11 3.400v11.200L1.800 9zM13 3.400h2.300v11.200H13z'/>" },
    { UiIcon::Play, "<path d='M3.800 2.500v13L15.600 9z'/>" },
    { UiIcon::Pause, "<path d='M4 3h3.600v12H4zM10.400 3H14v12h-3.600z'/>" },
    { UiIcon::StepForward, "<path d='M7 3.400v11.200L16.200 9zM2.700 3.400H5v11.200H2.700z'/>" },
    { UiIcon::Loop, "<path " KSVG_LINE("1.600") " d='M3 10V5.500h9.500M15 8v4.500H5.500'/><path d='M12 2.300v6.400l4-3.200zM6 9.300v6.400l-4-3.200z'/>" },
    { UiIcon::Snapshot, "<path fill-rule='evenodd' d='M6.200 2.600h5.600l1.200 2h3.800v11H1.200v-11H5zM12.600 9.800a3.600 3.600 0 1 1-7.200 0 3.600 3.600 0 1 1 7.200 0z'/><circle cx='9' cy='9.800' r='2.100'/>" },
    { UiIcon::Plus, "<path d='M7.300 2.200h3.400v5.100h5.100v3.400h-5.100v5.100H7.300v-5.100H2.200V7.300h5.100z'/>" },
    { UiIcon::Rulers, "<path fill-rule='evenodd' d='M1.500 1.500h15v5h-10v10h-5zM6.900 3v1.900h1.300V3zM9.700 3v1.900H11V3zM12.500 3v1.900h1.300V3zM3 6.900v1.300h1.900V6.900zM3 9.700V11h1.900V9.700zM3 12.500v1.300h1.900v-1.300zM3 3v1.900h1.900V3z'/>" },
    { UiIcon::Guides, "<path " KSVG_LINE("1.400") " d='M6.200 1v16M11.800 1v16M1 6.200h16M1 11.800h16'/>" },
    { UiIcon::PrevPage, "<path d='M13 2.500v13L4.500 9z'/>" },
    { UiIcon::NextPage, "<path d='M5 2.500v13L13.500 9z'/>" },
    { UiIcon::FilmStrip, KSVG_FILM("#fff") },
    { UiIcon::Waveform, "<path d='M.6 8.300h2v1.400h-2zM3.400 6.200h1.400v5.600H3.400zM5.900 3.600h1.400v10.800H5.900zM8.300 6.400h1.400v5.200H8.300zM10.700 3.600h1.400v10.800h-1.400zM13.200 6.200h1.400v5.600h-1.400zM15.400 8.300h2v1.400h-2z'/>" },
    { UiIcon::VideoAndAudio, "<path fill-opacity='.75' d='M1 1.500h11.500V6H6v7H1z'/><path " KSVG_LINE("1.300") " d='M7 7.200h10v8.700H7z'/><path d='M8.600 10.900h1v1.300h-1zM10.400 9.300h1.200v4.500h-1.200zM12.500 9.300h1.200v4.500h-1.200zM14.500 10.900h1v1.300h-1z'/>" },
    { UiIcon::SearchInSource, "<path d='M4.600 1.500h9.900v3.200H8.300L6.600 6.500H4.600z'/><path d='M1 5h2.600v2.600h2.200A5.400 5.400 0 0 0 7.300 15.800H1z'/><circle cx='11.300' cy='10.400' r='3.300' " KSVG_LINE("1.500") "/><path " KSVG_LINE_R("1.900") " d='M13.900 13.200l2.800 3'/>" },
    { UiIcon::ProxyToggle, "<path " KSVG_LINE("1.500") " d='M3 7V3h8M15 11v4H7'/><path d='M10.500.700v4.600L14 3zM7.500 12.700v4.600L4 15z'/><path " KSVG_LINE_R("1.500") " d='M2.500 1.500 16 16.500'/><path fill-opacity='.7' d='M12 6h4v3.400h-4zM2 8.800h4v3.400H2z'/>" },

    // ---------- Project panel ----------
    { UiIcon::ListView, "<path d='M1 3h5.500v4.700H1zM1 10.300h5.500V15H1zM8.200 4.600h8.800v1.500H8.200zM8.200 11.900h8.800v1.500H8.200z'/>" },
    { UiIcon::IconView, "<path d='M2.800 2.600h12.400v8.800H2.800zM2.800 13h12.400v2.200H2.800z'/>" },
    { UiIcon::FreeformView, "<path d='M.5 4h9.300v1.500H2.600v4.900H.5zM4 6.300h9.200v1.100H6.300v4.700H4zM7.800 8.200h9.700v6.200H7.800z'/>" },
    { UiIcon::Folder, KSVG_FOLDER },
    { UiIcon::NewBin, KSVG_FOLDER },
    { UiIcon::FolderBreadcrumb, "<path fill-rule='evenodd' d='M1 3h5.400l1.500 1.800H17V15.200H1zM5.500 6.800 2.900 10h1.800v3.200h6.500v-1.600H6.300V10h1.800z'/>" },
    { UiIcon::SearchBin, "<path fill-rule='evenodd' d='M1 3h5.400l1.500 1.800H17V15.200H1zM13 8.900a2.900 2.900 0 1 0-4.600 2.300L6.500 13.200l1 1 2.200-2.500A2.900 2.900 0 0 0 13 8.900zM11.700 8.900a1.600 1.600 0 1 1-3.200 0 1.600 1.600 0 1 1 3.200 0z'/>" },
    { UiIcon::SortUp, "<path " KSVG_LINE("2") " d='M9 16.500V3M3.500 8.300 9 2.800l5.500 5.500'/>" },
    { UiIcon::SortDown, "<path " KSVG_LINE("2") " d='M9 1.500V15M3.500 9.700 9 15.200l5.500-5.500'/>" },
    { UiIcon::SortOrder, "<path d='M1.800 3h14.400v1.800H1.800zM1.800 8.100h11.400v1.800H1.800zM1.800 13.200h7.800V15H1.800z'/>" },
    { UiIcon::ProjectWritable, "<path fill='#3cba8d' d='M12.700 1.200l4.100 4.100-1.800 1.800-4.100-4.100zM10.100 3.800l4.100 4.100-7.500 7.500L1 17 2.600 11.300z'/>" },
    { UiIcon::AutomateToSeq, "<path d='M.6 4.400h5v9.200h-5zM6.800 4.400h4v9.200h-4zM12 4.400h2.400v9.200H12zM15.600 4.400h1.700v9.200h-1.700z'/>" },
    { UiIcon::NewItem, "<path d='M3 2.500h12.500v13H9.300V9.300H3z'/><path fill-opacity='.65' d='M3.200 10.500h4.900v4.900z'/>" },
    { UiIcon::Trash, "<path fill-rule='evenodd' d='M6.200 1.200h5.600v1.700h3.900v1.700h-.9V16.800H3.200V4.600h-.9V2.900h3.900zM4.700 4.600v10.700h8.600V4.600z'/><path d='M6 6.300h1.300v7.400H6zM8.350 6.300h1.300v7.400h-1.300zM10.700 6.300H12v7.400h-1.300z'/>" },
    { UiIcon::Sequence, "<path fill='#6f8fd6' d='M4 4.500h3.400V6H4zM1 7.300h6.400v1.500H1zM10.600 4.500h6V6h-6zM10.600 7.300h3.800v1.500h-3.800z'/><path fill='#3aa87f' d='M2.400 10.300h5v1.500h-5zM4 13h3.400v1.500H4zM10.600 10.300h3.800v1.500h-3.800zM10.600 13h6.200v1.500h-6.200z'/><path fill='#8c8c8c' d='M8.200 1h1.600v16H8.200z'/><path fill='#d8d8d8' d='M7.400.6h3.200v2.300H7.400z'/>" },
    { UiIcon::MediaAV, "<path fill='#b194e8' fill-rule='evenodd' d='M.8.8h12.700v6.300H5.400v5.700H.8zM1.900 2v1.400h1.300V2zM1.900 4.700v1.400h1.300V4.700zM1.900 7.400v1.400h1.300V7.400zM1.900 10.100v1.400h1.300v-1.400zM11.100 2v1.400h1.300V2zM11.100 4.700v1.400h1.300V4.700z'/><path fill='#34c08c' fill-rule='evenodd' d='M6.300 8h11.200v9.200H6.300zM7.600 9.300v2.500h1.500V11h1v.8h1.500v-1h1v1h1.500V11h1v.8h1.100V9.300zM7.600 13.200v2.700h8.600v-2.700h-1.100v.9h-1v-.9h-1.500v1h-1v-1h-1.500v.9h-1v-.9z'/>" },
    { UiIcon::MediaVideo, KSVG_FILM("#b194e8") },
    { UiIcon::MediaAudio, "<path fill='#34c08c' d='M.6 8.300h2v1.400h-2zM3.400 6.200h1.400v5.600H3.400zM5.900 3.600h1.400v10.800H5.900zM8.300 6.400h1.400v5.200H8.300zM10.700 3.600h1.400v10.800h-1.400zM13.200 6.200h1.400v5.600h-1.400zM15.400 8.300h2v1.400h-2z'/>" },
    { UiIcon::MediaStill, "<path fill='#d98fcd' fill-rule='evenodd' d='M1.500 3h15v12h-15zM3 4.500v9h12v-9z'/><path fill='#d98fcd' d='M4 12.500l3.300-4.300 2.500 3 1.500-1.500 2.700 2.800z'/><circle cx='12' cy='7' r='1.300' fill='#d98fcd'/>" },

    // ---------- Effect Controls ----------
    { UiIcon::StopwatchOff, KSVG_STOPWATCH },
    { UiIcon::StopwatchOn, KSVG_STOPWATCH "<path d='M9 10.300V6.200a4.100 4.100 0 0 1 4.100 4.100z'/>" },
    { UiIcon::Reset, "<path " KSVG_LINE("1.700") " d='M4.500 6H10.200a4.300 4.300 0 0 1 0 8.600H6'/><path d='M6.500 1.800v8.400L1.500 6z'/>" },
    { UiIcon::KeyPrev, "<path d='M12.500 3v12L4.500 9z'/>" },
    { UiIcon::KeyNext, "<path d='M5.500 3v12l8-6z'/>" },
    { UiIcon::KeyNav, "<path d='M9 3l6 6-6 6-6-6z'/>" },
    { UiIcon::KeyNavHollow, "<path " KSVG_LINE("1.500") " d='M9 3.500 14.500 9 9 14.500 3.500 9z'/>" },
    { UiIcon::KeyLinear, "<path d='M9 1.500 16.500 9 9 16.500 1.500 9z'/>" },
    { UiIcon::KeyBezier, "<path d='M3 1.500h12L10.500 9l4.500 7.500H3L7.500 9z'/>" },
    { UiIcon::KeyAutoBezier, "<circle cx='9' cy='9' r='6.500'/>" },
    { UiIcon::KeyHold, "<path d='M3 3h12v12H3z'/>" },
    { UiIcon::KeyEaseIn, "<path d='M3 1.500h6L15 9l-6 7.500H3L7.500 9z'/>" },
    { UiIcon::KeyEaseOut, "<path d='M15 1.500H9L3 9l6 7.500h6L10.500 9z'/>" },
    { UiIcon::RangeArrow, "<path d='M9 2l4.500 5.500h-9zM9 16l4.500-5.500h-9z'/>" },
    { UiIcon::FxIcon, KSVG_FX },
    { UiIcon::FxIconOff, KSVG_FX "<path " KSVG_LINE("1.500") " d='M2 16 16 2'/>" },
    { UiIcon::ChevronDown, "<path " KSVG_LINE_R("2.200") " d='M3.500 6.200 9 11.800l5.500-5.600'/>" },
    { UiIcon::ChevronRight, "<path " KSVG_LINE_R("2.200") " d='M6.200 3.500 11.800 9l-5.600 5.500'/>" },
    { UiIcon::EcSourcePill, KSVG_FILM("#fff") },
    { UiIcon::EcSeqPill, "<path d='M8.200 1h1.600v16H8.200zM3.400 4.300h3.800v1.500H3.400zM.8 7.100h6.400v1.500H.8zM2.400 9.900h4.800v1.500H2.400zM10.800 4.300h5v1.500h-5zM10.800 7.100h2.700v1.500h-2.700zM10.800 9.900h6.400v1.500h-6.400z'/>" },
    { UiIcon::PlayAudio, "<path d='M2 3.500v11L9.500 9z'/><path " KSVG_LINE_R("1.400") " d='M11 6.200a4 4 0 0 1 0 5.600M13.500 4a7 7 0 0 1 0 10'/>" },
    { UiIcon::OpenInPanel, "<path " KSVG_LINE("1.500") " d='M8 3H2.500v12.500H15V10'/><path " KSVG_LINE("1.700") " d='M8 10l6.500-6.500'/><path d='M10 1.500h6.500V8z'/>" },
    { UiIcon::Filter, "<path d='M1.800 2.500h14.400L10.800 9v6.500L7.200 13V9z'/>" },
    { UiIcon::SplitView, "<path " KSVG_LINE("1.500") " d='M2 3.500h14v11H2zM9 3.500v11'/>" },
};

#undef KSVG_LINE
#undef KSVG_LINE_R
#undef KSVG_SPEAKER
#undef KSVG_FOLDER
#undef KSVG_BRACE_L
#undef KSVG_BRACE_R
#undef KSVG_FX
#undef KSVG_STOPWATCH
#undef KSVG_FILM

} // namespace kinetik::ui
