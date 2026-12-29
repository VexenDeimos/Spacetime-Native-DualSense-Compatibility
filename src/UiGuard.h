#pragma once
// Included in the plugin's private namespace after the checked read helpers.
// Run only on Spacetime's game thread and only for a shortcut candidate.
NativeMenus standaloneMenus{};

bool prepareStandaloneUI(const uint8_t* bytes,size_t length,uintptr_t game,size_t imageSizeBytes) {
    standaloneMenus={};
    if(!game || !bytes || !uiSlot || imageSizeBytes<sizeof(uintptr_t)) return false;
    const auto imagePage=[game,imageSizeBytes](uintptr_t ptr,bool code) {
        if(ptr<game || ptr-game>imageSizeBytes-sizeof(uintptr_t)) return false;
        MEMORY_BASIC_INFORMATION info{};
        if(!VirtualQuery(reinterpret_cast<const void*>(ptr),&info,sizeof(info)) ||
           reinterpret_cast<uintptr_t>(info.AllocationBase)!=game ||
           info.Type!=MEM_IMAGE || info.State!=MEM_COMMIT ||
           (info.Protect&(PAGE_GUARD|PAGE_NOACCESS))) return false;
        const auto flags=info.Protect&0xffu;
        if(!code) return flags==PAGE_READONLY || flags==PAGE_READWRITE || flags==PAGE_WRITECOPY;
        return flags==PAGE_EXECUTE || flags==PAGE_EXECUTE_READ ||
               flags==PAGE_EXECUTE_READWRITE || flags==PAGE_EXECUTE_WRITECOPY;
    };
    if(!imagePage(uiSlot,false) || uiSlot%alignof(uintptr_t)!=0) {
        message("UI guard unavailable: invalid singleton slot (ID %u).",uiId);
        return false;
    }
    const auto target=[&](uint32_t id) -> uintptr_t {
        const auto rva=address(bytes,length,id);
        if(!rva || rva>=imageSizeBytes || !imagePage(game+rva,true)) {
            message("UI guard unavailable: invalid native function (ID %u).",id);
            return 0;
        }
        return game+rva;
    };
    const auto intern=target(uiInternId);
    const auto release=target(uiReleaseId);
    const auto open=target(uiIsOpenId);
    if(!intern || !release || !open || intern==release || open==intern || open==release)
        return false;
    standaloneMenus={reinterpret_cast<NativeMenus::Intern>(intern),
                     reinterpret_cast<NativeMenus::Release>(release),
                     reinterpret_cast<NativeMenus::IsOpen>(open)};
    if(diagnostics) message("UI guard ready: native IsMenuOpen.");
    return true;
}

bool standaloneGameplay() {
    uintptr_t ui{};
    uint8_t probe{};
    if(!uiSlot || !snapshot(uiSlot,ui) || !ui || ui%alignof(uintptr_t)!=0 ||
       !snapshot(ui,probe)) {
        if(diagnostics) message("Shortcut blocked: UI singleton unavailable.");
        return false;
    }
    const auto* reason=standaloneMenus.blockReason(reinterpret_cast<const void*>(ui));
    if(reason && diagnostics) message("Shortcut blocked: %s.",reason);
    return !reason;
}
