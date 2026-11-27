/* SPDX-License-Identifier: BSD-3-Clause
 * Common lifecycle, dedicated silicon operations. AU keeps its independently
 * qualified implementation. No timer/status path can retire a failure latch. */
extern void rtwn_efuse_read(struct rtwn_softc *,uint8_t *,size_t);
bool RTWUSBController::isLegacyRecoveryFamily() const {
    return false;
}
bool RTWUSBController::familyRecoveryAvailable() const {
    return attached_&&present_&&usbOpened_&&usb_&&!sleeping_&&!closing_&&!stopping_&&usbError_==kIOReturnSuccess&&completionLock_&&rxRecovery_.initialDrainError==kIOReturnSuccess;
}
bool RTWUSBController::familyRecoveryDrained() const {
    if(!completionLock_)return false;
    const IOInterruptState lock=IOSimpleLockLockDisableInterrupt(completionLock_);
    const bool drained=rtw_transfer_drained(&ledger_)!=0&&!rxRecovery_.initialDrainMask;
    IOSimpleLockUnlockEnableInterrupt(completionLock_,lock);return drained;
}
int RTWUSBController::readLegacyRecoveryIdentity(bool compare) {
    return ENXIO;
    const int original=core_.core_error;core_.core_error=0;
    const uint32_t cfg=readRegister(R92C_SYS_CFG,4),bond=readRegister(R92C_HPON_FSM,4);
    const size_t bytes=512U;
    rtwn_efuse_read(&core_,recoveryLegacyRead_,bytes);
    int error=core_.core_error?core_.core_error:ioError(this);core_.core_error=original;
    if(error)return error;
    /* SYS_CFG contains live clocks/power bits. Compare only silicon cut,
     * foundry, bus/package, test/MP and chain bonding identity. */
    const uint32_t mask=R92C_SYS_CFG_CHIP_VER_RTL_M|R92C_SYS_CFG_VENDOR_UMC|
        R92C_SYS_CFG_TRP_VAUX_EN|R92C_SYS_CFG_TYPE_92C|R92C_SYS_CFG_BD_PKG_SEL|R92C_SYS_CFG_BD_HCI_SEL;
    if(compare){
        if(core_.chip!=recoveryLegacyChip_||(cfg&mask)!=recoveryLegacySysCfg_||
           (bond&0x00c00000U)!=recoveryLegacyBonding_||
           memcmp(recoveryLegacyRead_,recoveryLegacyROM_,bytes))return ENODEV;
    }else {
        recoveryLegacyChip_=core_.chip;recoveryLegacySysCfg_=cfg&mask;
        recoveryLegacyBonding_=bond&0x00c00000U;memcpy(recoveryLegacyROM_,recoveryLegacyRead_,bytes);
    }
    return 0;
}
int RTWUSBController::captureFamilyRecoveryIdentity() {
    
    const auto*b=rtw_backend_for_family(family_);
    if(!b||!(b->capabilities&RTW_BACKEND_CAP_KEXT_STATION)||!profile_||
       profile_->family!=family_||!read88IdentityDescriptor(&recoveryDescriptor_))return ENODEV;
    recoveryFamily_=family_;recoveryProfile_=profile_;recoveryUSB_=usb_;recoveryRX_=rxPipe_;
    recoveryEndpoints_=endpoints_;
    for(unsigned i=0;i<4;++i){recoveryTX_[i]=txPipes_[i];recoveryMPS_[i]=txMPS_[i];}
    recovery88Board_=r88Core_.board;
    familyIdentitySaved_=true;return 0;
}
bool RTWUSBController::matchesFamilyRecoveryIdentity() const {
    rtw_chip_identity_descriptor descriptor{};
    if(!familyIdentitySaved_||family_!=recoveryFamily_||profile_!=recoveryProfile_||
       !profile_||profile_->family!=family_||usb_!=recoveryUSB_||!usbOpened_||
       !read88IdentityDescriptor(&descriptor)||!same8814Descriptor(descriptor,recoveryDescriptor_))return false;
    {
        if(rxPipe_!=recoveryRX_||memcmp(&endpoints_,&recoveryEndpoints_,sizeof(endpoints_)))return false;
        for(unsigned i=0;i<4;++i)if(txPipes_[i]!=recoveryTX_[i]||txMPS_[i]!=recoveryMPS_[i])return false;
    }
    
    if(!owns88Discovery())return false;
    return true;
}
bool RTWUSBController::validateFamilyRecoveryBoard() const {
    if(!familyIdentitySaved_)return true; /* attach captures the first completed read */
    if(family_!=recoveryFamily_)return false;
    
    {
        rtw88_board board=r88Core_.board;
        /* Decoded immutable fields below retain cut/vendor/path identity. */
        board.sys_cfg=recovery88Board_.sys_cfg;board.power_control=recovery88Board_.power_control;
        return !memcmp(&board,&recovery88Board_,sizeof(board));
    }
    
    
    
    
    return false;
}
int RTWUSBController::reidentifyFamilyRecovery() {
    if(!familyRecoveryDrained()||!matchesFamilyRecoveryIdentity())return ENODEV;
    freeTransfers();int error=0;
    {
        /* OTP requires running firmware on B/C. Reconstruct only the typed
         * context here; bootstrap compares its complete saved board before
         * MAC/PHY/station initialization can consume the new ROM. */
        const rtw88_fw_bus bus{this,r88Read,r88Write,r88Bulk,delayUS,nullptr,nullptr};
        error=prepare88Identity(bus);if(!error)error=rtw88_boot_identify(&r88Core_);
    }
    
    return error;
}
int RTWUSBController::beginFamilyStart() {
    
    if(familyIdentitySaved_&&(!matchesFamilyRecoveryIdentity()||!validateFamilyRecoveryBoard()))return ENODEV;
    const int error=familyRecovery_.begin(core_.core_error,familyRecoveryAvailable(),familyRecoveryDrained());
    return error;
}
void RTWUSBController::failFamilyStart(int error) {
    if(familyRecovery_.starting||familyRecovery_.diag.failure!=(uint32_t)error||!familyRecovery_.diag.failures)
        familyRecovery_.failed(error);
}
void RTWUSBController::finishFamilyStart() {
    familyRecovery_.succeeded();
}
bool RTWUSBController::familyStopDrained() {
    if(!familyRecovery_.drainedStop(familyRecoveryDrained()))return false;
    if(familyIdentitySaved_&&!matchesFamilyRecoveryIdentity()){
        recordFamilyCleanup(ENODEV);return false;
    }
    return true;
}
void RTWUSBController::recordFamilyCleanup(int error) {
    familyRecovery_.cleaned(error);
    if(error&&!core_.core_error)core_.core_error=error;
}
int RTWUSBController::recoverFamilyForControl() {
    
    return familyRecovery_.recover(core_.core_error,[&]{return familyRecoveryAvailable();},
        [&]{return matchesFamilyRecoveryIdentity();},[&]{quiesce(false);},
        [&]{return familyRecoveryDrained();},[&]{return reidentifyFamilyRecovery();},[&]{core_.core_error=0;});
}
void RTWUSBController::finishFamilyStopAfterDrain() {
    if(!familyRecovery_.pendingStop||familyRecovery_.inStop||familyRecovery_.blocked||
       running_||!familyRecoveryAvailable()||!familyRecoveryDrained()||!matchesFamilyRecoveryIdentity())return;
    /* Completing a stopped epoch never performs recovery or starts hardware. */
    stop88();
}
void RTWUSBController::publishFamilyRecoveryDiagnostics() {
    
    const auto&d=familyRecovery_.diag;
    publishDiagnosticCounter("RTWDiagFamilyRecoveryStage",d.stage);publishDiagnosticCounter("RTWDiagFamilyRecoveryResult",d.result);
    publishDiagnosticCounter("RTWDiagFamilyRecoveryFailure",d.failure);publishDiagnosticCounter("RTWDiagFamilyRecoveryFirstFailure",d.firstFailure);
    publishDiagnosticCounter("RTWDiagFamilyRecoveryCleanup",d.cleanup);publishDiagnosticCounter("RTWDiagFamilyRecoveryIdentity",d.identity);
    publishDiagnosticCounter("RTWDiagFamilyRecoveryStarts",d.starts);publishDiagnosticCounter("RTWDiagFamilyRecoveryFailures",d.failures);
    publishDiagnosticCounter("RTWDiagFamilyRecoveryAttempts",d.attempts);publishDiagnosticCounter("RTWDiagFamilyRecoverySuccesses",d.successes);
    publishDiagnosticCounter("RTWDiagFamilyRecoveryConsecutive",d.consecutive);publishDiagnosticCounter("RTWDiagFamilyRecoveryDeferredStop",familyRecovery_.pendingStop?1:0);
}
