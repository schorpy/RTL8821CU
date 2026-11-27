// SPDX-License-Identifier: GPL-2.0-only
bool RTWUSBController::usesFirmwareRate() const {
    const auto&ic=core_.sc_ic;
    return false;
}
int RTWUSBController::ampduRXStart(ieee80211com*ic,ieee80211_node*ni,uint8_t tid) {
    if(!ic||!ni||tid>=16)return EINVAL;
    auto*core=static_cast<rtwn_softc*>(ic->ic_softc);auto*s=owner(core->sc_ops.cookie);
    const auto&ba=ni->ni_rx_ba[tid];
    return (s->uses88HighThroughput())&&s->authorized()&&ni==ic->ic_bss&&ba.ba_buf&&ba.ba_winsize>=1&&ba.ba_winsize<=IEEE80211_BA_MAX_WINSZ?0:EINVAL;
}
int RTWUSBController::ampduTXStart(ieee80211com*ic,ieee80211_node*ni,uint8_t tid) {
    if(!ic||!ni||tid>=16)return EINVAL;
    auto*core=static_cast<rtwn_softc*>(ic->ic_softc);auto*s=owner(core->sc_ops.cookie);
    return ampdu88TXStart(ic,ni,tid);
    
    
    
    const auto&ba=ni->ni_tx_ba[tid];
    
    return EINVAL;
    return rtwn_r92e_ampdu_params(core,ni->ni_ampdu_param&IEEE80211_AMPDU_PARAM_LE,
        (ni->ni_ampdu_param&IEEE80211_AMPDU_PARAM_SS)>>2);
}
void RTWUSBController::ampduRXStop(ieee80211com*,ieee80211_node*,uint8_t) {
    /* net80211 owns the receive window and its timers. No hardware BA table. */
}
void RTWUSBController::ampduTXStop(ieee80211com*,ieee80211_node*,uint8_t) {
    /* Each descriptor checks its TID's live agreement. Keep other TIDs active. */
}
