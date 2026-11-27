// SPDX-License-Identifier: GPL-2.0-only
bool RTWUSBController::usesLegacyHighThroughput() const {
    const auto&ic=core_.sc_ic;const auto&r=core_.rate_config;
    return false;
}
bool RTWUSBController::acceptsLegacyReceiveRate(const rtw_rx_packet&p) const {
    if(p.rate_index<12)return true;
    return false;
}
uint8_t RTWUSBController::legacyHostHTRate() const {
    const auto&r=rateControl_;
    if(r.hostHTCount&&r.hostHTIndex<r.hostHTCount&&
       (core_.rate_config.rate_mask&(1U<<r.hostHTRates[r.hostHTIndex])))
        return r.hostHTRates[r.hostHTIndex];
    /* A stale feedback epoch disables adaptation, retaining a conservative
     * negotiated explicit rate until the next complete transport reset. */
    for(uint8_t hw=12;hw<20;++hw)if(core_.rate_config.rate_mask&(1U<<hw))return hw;
    return 0;
}
bool RTWUSBController::usesLegacyFirmwareRate() const {
    const auto&ic=core_.sc_ic;
    /* CU RUN is entered only after both firmware MACID masks and initial
     * rates have been programmed successfully. It has no CCX/AMRR path. */
    return false;
}
rtw_packet_error RTWUSBController::decodeUSBFrame(rtw_rx_iterator*it,
    rtw_8192eu_rx_frame*out,uint8_t*reportType) const {
    if(out)memset(out,0,sizeof(*out));
    if(reportType)*reportType=0;
    if(!out||!reportType)return RTW_PACKETS_BAD_ARGUMENT;
    
    
    
    
    return decode88USBFrame(it,out,reportType);
    
    
    
    
}
