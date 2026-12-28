"""Compile trusted translation resources to a typed, dependency-free catalog."""
import json
import sys
from pathlib import Path

SPRITE_KEYS = """title start mode next target yes no ready missing invalid data blocked unavailable
failed queued controls checking exit trace events brand subtitle version launch
status settings songs updates awards backup about openGame verify tune manage release
progress protect credits pending prototype unchanged select back quit move refresh
confirm confirmTitle confirmHint reconnect verified checkFailed detected supported
directory hash launcher creator original gameCredit libraries fonts project noNext
notApp missingFile badNro badData noLaunch waiting noDevice details metrics ok system
frames times startup memory response cpu clocks cleanup videoError finish statsTitle""".split()

EXTRA_KEYS = """stateReady stateNotFound stateIncomplete stateCorrupted stateUnsupported
stateUnknownBuild stateVerifyError stateUnverified fieldStatus fieldVersion fieldPath
fieldExec fieldData fieldSongs fieldSaves fieldAwards fieldSpace fieldVerify actVerify
actCancel actRefresh valNotFound valFound valUnavailable valUnknown valUnverified
valCancelled valVerifying valHashNro valHashXex valCheckData valDiscovering
valCorePartial valStructOk valNroVerified valNroUnknown valNroCorrupt valMissingNro
valReadError valPathError valMulti5Ok valMulti5Unver valXexUnsup valXexCorrupt
valDataIncomp valDataCorrupt valMissingCfg valMerged valPackages valPackage valFiles
valFile valProfiles valProfile valAlt valNacpHint valManifestOk valFastCheck
valVerifyFirst valPreLaunch valCancelHint valFree valDirs valCore
statDiscovery statVerifyFps
setControlMode setModeController setModeGuitar setModeTap
setModeDescController setModeDescGuitar setModeDescTap setMotionWhammy setWhammySens
setMotionStar setStarPowerSens setStrumMode setLanguage setEnabled setDisabled
setOffGuitarOnly setController setStrumBlocked setLangLocked setApply setApplyShort
setResetSens setResetSensShort setDiscard setDiscardShort setRestore
setRestoreShort setSavedBadge setUnsavedBadge setErrorBadge setPendingNote
setCoupledNote setMotionNeedsGuitar setTapLockedNotice setSensLocked setSensLockedNotice
setSensResetOk setSensClampedNote setSavedOk setDiscardedOk setRestoredOk
setStrumNotice setLangNotice setBackupReady setBackupAuto setNoChanges
setErrNotFound setErrInvalidToml setErrExternal setErrSpace setErrBackup
setErrWrite setErrRollback setErrNoBackup setErrConflict setErrRecovery
setRecoveredOk statSettingsIo
songEmpty songCount songDetails songTransfer songDelete songCancel songConfirmDel
songDelTitle songDelWarn songDelOk songDelErr songNoSelect songServerOn
songServerOff songServerBusy songUrlLabel songCodeLabel songProgLabel songStopBtn
songHintNav songTransferNote songServerErr statSongsIo
updTitle updCheck updInstall updRestart updCancel updGh3Header updLauncherHeader
updInstalled updLatest updStatus updNotes updInstallerReq updChecking
updDownloading updVerifying updInstalling updReadyRestart updIdleHint
updNoInstall updUpToDate updAvailable updUnknownVer updUnableCheck
updUnavailable updIncompatible updCancelled statUpdatesIo
achTitle achFilterAll achFilterUnlocked achFilterLocked achLocked achUnlocked
achNoData achEmptyFilter achHintNav achReadOnly achProgressUnknown
statAchIo statBackup
bUser bLast bAvailable bNone bSave bAchievements bSettings bCreate bRestore bBack
bDate bSize bVerified bInstall bWarn bWarn2 bDelete bReplace bFirst bConfirm bWork bCommit
bReady bCreated bRestored bRecovered bCancel bSpace
bInvalid bError bBlocked bIncompatible bChanged bCheck""".split()

KEYS = SPRITE_KEYS + EXTRA_KEYS


def unique(pairs):
    result = {}
    for name, value in pairs:
        if name in result:
            raise ValueError(f"duplicate key {name}")
        result[name] = value
    return result


def compile_catalog(raw):
    values = json.loads(raw.decode("utf-8"), object_pairs_hook=unique)
    if not isinstance(values, dict) or set(values) != set(KEYS):
        raise ValueError("wrong catalog keys")
    literals = []
    for key in KEYS:
        value = values[key]
        if (not isinstance(value, str) or not value.strip() or not value.isprintable()
                or any(c in value for c in "{}") or len(value.encode()) > 76):
            raise ValueError(f"invalid diagnostic string {key}")
        literals.append(json.dumps(value, ensure_ascii=False))
    return ("#pragma once\n#include <array>\nnamespace app {\n"
            "enum class Key {" + ",".join(KEYS) + "};\n"
            "inline constexpr unsigned kSpriteKeyCount = " + str(len(SPRITE_KEYS)) + ";\n"
            "using Catalog = std::array<const char*, " + str(len(KEYS)) + ">;\n"
            "inline constexpr Catalog english{{" + ",\n".join(literals) + "}};\n"
            "inline const char* text(Key key, const Catalog& locale = english) {\n"
            "    auto i = static_cast<unsigned>(key);\n"
            "    return locale[i] && *locale[i] ? locale[i] : english[i];\n}\n}\n")


if __name__ == "__main__":
    Path(sys.argv[2]).write_text(compile_catalog(Path(sys.argv[1]).read_bytes()), encoding="utf-8")
