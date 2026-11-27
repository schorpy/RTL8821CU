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
    
    
    
    return RTW_PACKETS_BAD_ARGUMENT;
    rtw_92c_rx_frame old{};
    auto result=rtw_92c_rx_next(it,false,&old);
    if(result!=RTW_PACKETS_OK)return result;
    /* Normalize gen1's separate HT indicator into the common HW-rate range;
     * live HT20/chain admission is checked after structural aggregate QA. */
    out->payload=old.packet;
    if(old.ht&&!old.report_type)out->payload.rate_index=(uint8_t)(12U+old.packet.rate_index);out->report_is_c2h=old.report_type!=0;
    out->security_code=old.security_code;out->sw_decrypt_required=old.sw_decrypt_required;
    *reportType=old.report_type;return RTW_PACKETS_OK;
}
bool RTWUSBController::uses8814FirmwareRate() const {
    return false;
}
void RTWUSBController::handle8814C2H(const uint8_t*bytes,size_t length) {
    rtw_8814au_c2h_event event{};
    auto result=rtw_8814au_parse_c2h(bytes,length,acRateReady_?&acRateConfig_:nullptr,&event);
    if(result==RTW_8814AU_C2H_MALFORMED){++rateControl_.invalid;return;}
    if(result==RTW_8814AU_C2H_IGNORED){++rateControl_.ignored;return;}
    
}
