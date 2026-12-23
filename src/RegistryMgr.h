#pragma once
#include <string>
#include <vector>
#include <windows.h>
#include <functional>

struct ProgramInfo {
    std::wstring displayName;
    std::wstring displayVersion;
    std::wstring publisher;
    std::wstring uninstallString;
    std::wstring registryKeyPath;
    std::wstring displayIcon; // Path to icon
    int iconIndex = -1; // Index in the image list
    std::wstring installDate; // YYYYMMDD format
    DWORD estimatedSize = 0; // Size in KB
    bool isGhost = false; // true if files don't exist but registry remains
    std::wstring installLocation;
    std::wstring lastUsedDate;
    std::wstring packageFullName; // MSIX/스토어 앱 패키지 전체 이름 (일반 프로그램은 빈 값)
};

class RegistryMgr {
public:
    static std::vector<ProgramInfo> getInstalledPrograms();
    
    // Normal uninstall via UninstallString
    static bool uninstallProgram(const ProgramInfo& info, std::function<void()> onFinished = nullptr);

    // 스토어(MSIX) 앱 삭제: PackageManager.RemovePackageAsync를 백그라운드에서 실행
    static bool uninstallStorePackage(const ProgramInfo& info,
        std::function<void(bool success, const std::wstring& error)> onFinished);

    // 삭제 프로그램 파일이 실제로 없는지 (msiexec 등 시스템 명령은 false)
    static bool isUninstallerMissing(const ProgramInfo& info);

    // 파일 없이 레지스트리만 남은 유령 항목을 목록에서 제거
    static bool removeGhostEntry(const ProgramInfo& info);
    
    // Force remove registry key and attempt to shred remaining files in install location
    static bool forceRemoveProgram(const ProgramInfo& info, bool& rebootRequired, bool& needSafeMode, std::wstring& outResolvedPath, std::vector<std::wstring>& outServices);
    static bool forceRemoveProgram(const ProgramInfo& info, bool& rebootRequired);

    // Schedule 1-shot Safe Mode purge and auto-reboot to normal mode
    static bool scheduleSafeModePurge(const std::wstring& targetDir, const std::vector<std::wstring>& serviceNames);
    static int RunSafePurgeService();

    static std::wstring fetchLastUsedDate(const std::wstring& installLocation, const std::wstring& uninstallString);

    static bool isContextMenuEnabled();
    static bool setContextMenuEnabled(bool enable);

private:
    static void scanRegistryKey(HKEY rootKey, const std::wstring& subKey, std::vector<ProgramInfo>& programs);
    static void scanStorePackages(std::vector<ProgramInfo>& programs);
    static std::wstring getRegString(HKEY key, const std::wstring& valueName);
    static DWORD getRegDword(HKEY key, const std::wstring& valueName);
};
