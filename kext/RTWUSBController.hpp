#pragma once
/* RTL8192EU USB station controller. The imported net80211 stack owns RSN,
 * software CCMP, replay checks and controlled-port authorization. */
#include <IOKit/network/IOEthernetController.h>
#include <IOKit/network/IOEthernetInterface.h>
#include <IOKit/IOWorkLoop.h>
#include <IOKit/IOCommandGate.h>
#include <IOKit/IOInterruptEventSource.h>
#include <IOKit/IOTimerEventSource.h>
#include <IOKit/IOBufferMemoryDescriptor.h>
#include <kern/thread_call.h>
#include <IOKit/usb/IOUSBHostInterface.h>
#include <IOKit/usb/IOUSBHostPipe.h>
#include "../vendor/rtwn/rtwnvar.h"
#include "RTWControl.h"
#include "rtw/USBDescriptors.h"
#include "rtw/RTL8192EUDataPath.h"
#include "rtw/USBPackets.h"
#include "rtw/USBRXCapacity.h"
#include "rtw/USBWiFiProfiles.h"
#include "rtw/FamilyBackend.h"
#include "rtw/SignalSample.h"
#include "rtw/DFSStation.h"
#include "rtw/ScanDiagnostics.hpp"
#include "rtw/StationRecovery.hpp"
#include "rtw/USBWiFiFirmware.h"
#include "rtw/RTL8192CDataPath.h"
#include "rtw/RTL8192EU.h"
#include "rtw/RTW88PHYOperating.h"
#include "rtw/RTW88Coex.h"
#include "rtw/RTW88Station.h"
#include "rtw/RTW88RX.h"
#include "rtw/RTW88USBDataPath.h"
#include "rtw/RTLRadioABI.h"
#include <net80211/ieee80211_amrr.h>

class RTWUSBController final : public IOEthernetController {
    OSDeclareDefaultStructors(RTWUSBController)
public:
    bool start(IOService *) override;
    void stop(IOService *) override;
    void free() override;
    IOWorkLoop *getWorkLoop() const override;
    IOReturn getHardwareAddress(IOEthernetAddress *) override;
    IOReturn enable(IONetworkInterface *) override;
    IOReturn disable(IONetworkInterface *) override;
    UInt32 outputPacket(mbuf_t, void *) override;
    UInt32 getFeatures() const override;
    IOReturn getPacketFilters(const OSSymbol *, UInt32 *) const override;
    IOReturn setMulticastMode(bool) override;
    IOReturn setMulticastList(IOEthernetAddress *, UInt32) override;
    IOReturn selectMedium(const IONetworkMedium *) override;
    bool setLinkStatus(UInt32, const IONetworkMedium * = nullptr,
                       UInt64 = 0, OSData * = nullptr) override;
    IOReturn message(UInt32, IOService *, void * = nullptr) override;
    IOReturn setPowerState(unsigned long, IOService *) override;
    IOReturn newUserClient(task_t, void *, UInt32, OSDictionary *, IOUserClient **) override;
    IOReturn controlRequest(uint32_t, const void *, size_t, void *, size_t *);
    IOReturn callPlatformFunction(const OSSymbol *, bool, void *, void *, void *, void *) override;
    IOReturn callPlatformFunction(const char *, bool, void *, void *, void *, void *) override;
    bool radioHookActive() const { return radioDataHook_ != nullptr; }
    rtl_radio_rx_fn radioHookFn() const { return radioDataHook_; }
    void *radioHookCtx() const { return radioDataHookCtx_; }
protected:
    IOReturn registerWithPolicyMaker(IOService *) override;
    bool configureInterface(IONetworkInterface *) override;
    IOOutputQueue *createOutputQueue() override;
private:
    enum { RXSlots = 4, TXCapacity = 4352, TXDataSlots = 10, RadioTxQueueMax = 32 }; /* TX slots 14,15: AWDL/control only */
    enum GateOperation { Initialize = 1, Shutdown, Enable, Disable, Output,
                         Control, Terminated, Sleep, Wake, TeardownReady, RadioABI };
    struct Transfer {
        RTWUSBController *owner;
        IOBufferMemoryDescriptor *memory;
        IOUSBHostPipe *pipe;
        unsigned index;
        uint32_t submitted, actual, generation;
        IOReturn result;
        bool prepared;
    };
    struct OutputCall { mbuf_t packet; bool consumed; };
    struct ControlCall { uint32_t selector; const void *input; size_t length;
                         void *output; size_t *outputLength; };
    struct RadioABICall { const char *fn; void *p1; void *p2; IOReturn result; };
    IOUSBHostInterface *usb_ = nullptr;
    IOUSBHostPipe *rxPipe_ = nullptr;
    IOUSBHostPipe *txPipes_[4]{};
    uint16_t txMPS_[4]{};
    rtw_usb_endpoints endpoints_{};
    IOWorkLoop *loop_ = nullptr;
    IOCommandGate *gate_ = nullptr;
    IOInterruptEventSource *completionEvent_ = nullptr;
    IOTimerEventSource *scanTimer_ = nullptr, *calibTimer_ = nullptr, *watchdogTimer_ = nullptr;
    /* Activity LED (RTL8821CU): blinks while data frames move. */
    IOTimerEventSource *ledTimer_ = nullptr;
    uint32_t ledTraffic_ = 0, ledSeen_ = 0;
    bool ledOn_ = false, ledActive_ = false;
    static void ledAction(OSObject *, IOTimerEventSource *);
    IOSimpleLock *completionLock_ = nullptr;
    IOLock *lifecycleLock_ = nullptr;
    Transfer transfers_[RTW_TRANSFER_SLOTS]{};
    rtw_transfer_ledger ledger_{};
    /* Only the observed zero-byte RX transaction error is eligible, and only
     * on integrated station backends sharing this IOUSBHost RX transport.
     * All old endpoint reads must drain before a new RX epoch is submitted. */
    struct RXRecovery {
        enum Stage : uint32_t { Idle=0, Clear=1, RetryWait=2, Drain=3, Refill=4, Complete=5, Failed=6, Cancelled=7 };
        uint64_t errors = 0, attempts = 0, completed = 0, failures = 0, exhausted = 0;
        uint64_t clearAttempts = 0, clearFailures = 0, refillFailures = 0, transportRetries = 0, transportExhausted = 0;
        /* Initial station reads roll back synchronously; a later explicit start
         * owns the retry. Stop/ledger resets must not replenish this budget. */
        uint64_t initialErrors = 0, initialClearAttempts = 0, initialFailures = 0, initialExhausted = 0;
        uint32_t initialConsecutive = 0;
        IOReturn initialOriginalError = kIOReturnSuccess, initialClearResult = kIOReturnSuccess;
        /* Old startup completions remain attributable after EBUSY returns.
         * Each recorded status must be validated before ownership is reused. */
        uint32_t initialDrainMask = 0, initialDrainGeneration[RXSlots] = {0};
        IOReturn initialDrainError = kIOReturnSuccess;
        /* Ordinary shutdown must retain callback provenance too. These slots
         * are owned until their recorded metadata is validated and reclaimed. */
        uint32_t stopDrainMask = 0, stopDrainGeneration[RTW_TRANSFER_SLOTS] = {0};
        IOReturn stopDrainError = kIOReturnSuccess;
        uint64_t stopDrainFailures = 0;
        uint64_t startedMS = 0, nextAttemptMS = 0;
        uint32_t consecutive = 0, clearAttempt = 0, refillSlot = RXSlots;
        IOReturn originalError = kIOReturnSuccess, lastError = kIOReturnSuccess;
        IOReturn clearResult = kIOReturnSuccess, refillResult = kIOReturnSuccess;
        Stage stage = Idle, failureStage = Idle;
        uint8_t endpoint = 0;
        bool pending = false, cleared = false, refilling = false;
    } rxRecovery_{};
    rtwn_softc core_{};
    rtw_signal_sample signal_{};
    rtw::ScanDiagnostics scanDiag_{};
    uint64_t diagnosticPublicationGeneration_ = 0, diagnosticPublicationMonotonicMS_ = 0;
    const rtw_usb_wifi_profile *profile_ = nullptr;
    rtw_wifi_family family_ = RTW_WIFI_UNKNOWN;
#include "RTW88BackendMembers.inc"
#include "RTWFamilyRecoveryMembers.inc"
    device device_{};
    IOEthernetInterface *netif_ = nullptr;
    IONetworkStats *stats_ = nullptr;
    IOEthernetAddress mac_{};
    IOReturn usbError_ = kIOReturnSuccess;
    uint64_t txPackets_ = 0, rxPackets_ = 0, txErrors_ = 0, rxErrors_ = 0;
    uint64_t txQueueDrops_ = 0, txUSBTransferErrors_ = 0, txLinkDrops_ = 0;
    struct RateControl {
        ieee80211_amrr policy{};
        ieee80211_amrr_node node{};
        uint64_t requests = 0, pendingReports = 0, reports = 0;
        uint64_t failures = 0, retried = 0, invalid = 0, ignored = 0;
        uint64_t repeatedSequences = 0, changes = 0, resets = 0, htSampleCounter = 0;
        uint8_t bssid[6]{}, lastSequence = 0, finalRate = 0;
        uint8_t hostHTRates[20]{}, hostHTCount = 0, hostHTIndex = 0;
        bool active = false, seenSequence = false, requestedSinceReset = false;
    } rateControl_{};
    bool rateTransportFresh_ = false;
    uint64_t txHTPackets_ = 0, txAMPDUPackets_ = 0, rxBARPackets_ = 0;
    uint64_t rxAMSDUs_ = 0, rxLargeMPDUs_ = 0, rxMaxMPDU_ = 0;   /* frame shape (freeze investigation) */
    uint64_t txSlotWaits_ = 0, txReservedUsed_ = 0;              /* data held back / reserved TX slot used */
    uint64_t txAwdlMgmtRefused_ = 0, txAwdlDataRefused_ = 0;     /* AWDL frames refused: no TX slot */
    uint64_t radioTxBusy_ = 0;                                   /* rtlRadioTx answered busy (queue at RadioTxQueueMax) */
    static int ampduRXStart(ieee80211com *, ieee80211_node *, uint8_t);
    static int ampduTXStart(ieee80211com *, ieee80211_node *, uint8_t);
    static void ampduRXStop(ieee80211com *, ieee80211_node *, uint8_t);
    static void ampduTXStop(ieee80211com *, ieee80211_node *, uint8_t);
    bool usesFirmwareRate() const;
    bool usesLegacyFirmwareRate() const;
    bool usesLegacyHighThroughput() const;
    bool acceptsLegacyReceiveRate(const rtw_rx_packet &) const;
    uint8_t legacyHostHTRate() const;
    rtw_packet_error decodeUSBFrame(rtw_rx_iterator *, rtw_8192eu_rx_frame *, uint8_t *) const;
    struct RXDiagnostics {
        uint64_t aggregates = 0, bytes = 0, aggregateErrors = 0, c2h = 0;
        /* Nonempty successful reads; error length refers to structural preflight. */
        uint64_t lastReadBytes = 0, maxReadBytes = 0, lastAggregateErrorReadBytes = 0;
        /* Reason of failed aggregate preflight; no packet data exposed. */
        uint64_t aggregateTruncated = 0, aggregateMalformed = 0;
        uint64_t aggregateTooMany = 0, aggregateBadArgument = 0;
        uint64_t lastAggregateErrorOffset = 0, lastAggregateErrorFrames = 0;
        /* Frames in a structurally valid prefix of a damaged transfer;
         * subject to later CRC, security and net80211 admission checks. */
        uint64_t partialAggregates = 0, partialPrefixFrames = 0;
        uint64_t partialPrefixBytes = 0;
        uint64_t crcDrops = 0, icvDrops = 0, invalidFrameDrops = 0;
        /* Validated consume-only BlockAck is separate from rejected input.
         * Metadata only: never export packet bytes or MAC addresses. */
        uint64_t blockAckFiltered = 0;
        uint64_t rejectedControlSubtypes[16]{};
        uint64_t rejectedReasons[RTW_RX_REJECT_REASON_COUNT]{};
        uint64_t rejectLastReason = 0, rejectLastLength = 0, rejectLastMS = 0;
        uint64_t rejectLastType = 255, rejectLastSubtype = 255, rejectLastFlags = 0;
        uint64_t rejectLastVersion = 255, rejectLastSecurity = 0;
        uint64_t rejectLastSoftwareDecrypt = 0, rejectLastPHY = 0, rejectLastPHYBytes = 0;
        uint64_t rejectLastReceiverMatch = 0, rejectLastTransmitterMatch = 0;
        uint64_t rejectLastState = 0, rejectLastAuthorized = 0;
        uint64_t rejectLastReadBytes = 0, rejectLastRate = 255;
        uint64_t rejectLastBAControl = 65535, rejectLastBAFragment = 255;
        uint64_t hardwareDecryptDrops = 0, allocationDrops = 0;
        uint64_t copyDrops = 0, noNodeDrops = 0, protectedMPDUs = 0;
        uint64_t ethernetQueued = 0, handoffErrors = 0;
    } rxDiag_{};
    /* Observed associated downlink MPDUs before software decrypt/replay checks.
     * Cumulative raw MPDU counts/bytes are not delivered Ethernet throughput. */
    struct PerformanceDiagnostics {
        uint64_t rxRatePackets[12]{}, rxRateBytes[12]{};
        uint64_t rxMCSPackets[16]{}, rxMCSBytes[16]{};
        uint64_t rxVHTPackets[20]{},rxVHTBytes[20]{};
        uint64_t rxVHT20Packets=0,rxVHT40Packets=0,rxVHT80Packets=0,rxVHTUnknownBWPackets=0;
        uint64_t rxUnknownPackets = 0, rxUnknownBytes = 0;
        uint64_t rxHT20Packets = 0, rxHT40Packets = 0, rxHTUnknownBWPackets = 0;
        uint8_t rxLastCode = 255, rxLastRate500Kbps = 0;
    } perfDiag_{};
    uint64_t lastBeaconMs_ = 0;
    rtw_dfs_station dfsStation_{};
    uint8_t dfsTunedChannel_ = 0, dfsBoundChannel_ = 0, dfsBoundBSSID_[6]{};
    bool dfsBound_ = false, dfsTXHold_ = false;
    uint8_t dfsAppliedReduction_ = 0;
    int32_t dfsAppliedLimitMBM_ = INT32_MAX;
    int prepareDFSPower(unsigned);
    int candidateDFSPower(uint8_t,int32_t *,uint8_t *) const;
    bool dfsTXBlocked() const;
    bool dfsStateAllowed(ieee80211_state,unsigned) const;
    void dfsStateChanged(ieee80211_state,unsigned,int);
    bool dfsFrameAllowed(mbuf_t,ieee80211_node *) const;
    void observeDFSFrame(const uint8_t *,size_t,unsigned);
    int pauseDFSStationTX();
    void advanceDFSRecovery();
    void resetDFSStation(bool releaseTX = false);
    void stopDFSStation();
    struct CalibrationDiagnostics {
        uint64_t calls = 0, generation = 0, lastStartMS = 0;
        uint64_t lastMS = 0, maxMS = 0, thermalChanges = 0, thermalIQs = 0;
        uint64_t lastH2CPolls = 0, maxH2CPolls = 0, totalH2CPolls = 0;
        uint64_t lastH2CReadMS = 0, maxH2CReadMS = 0;
        uint32_t thermalBefore = 0, thermalAfter = 0, thermalState = 0;
        bool active = false;
    } calibDiag_{};
    enum WPARecoveryState { WPARecoveryIdle, WPARecoveryHandshake,
                            WPARecoverySearching, WPARecoveryAuthorized,
                            WPARecoveryFailed };
    struct WPARecovery {
        uint64_t lastMS = 0, remainingMS = 0, timeouts = 0;
        uint32_t retries = 0, state = WPARecoveryIdle, error = 0;
        uint32_t lastSupplicantState = 0;
        bool active = false;
    } wpaRecovery_{};
    bool usbOpened_ = false, present_ = false, runtimeLease_ = false;
    bool attached_ = false, running_ = false, enabled_ = false;
    bool radioReady_ = false, joinRequested_ = false, sleeping_ = false;
    bool userRadioDisabled_ = false;
    bool browseScanComplete_ = false;
    bool stopping_ = false, powerManaged_ = false, retainedForPending_ = false;
    bool powerRegistrationAttempted_ = false;
    IOReturn powerRegistrationResult_ = kIOReturnNotReady;
    void stopPowerManagement();
    bool macReady_ = false, closing_ = false;
    thread_call_t cleanupCall_ = nullptr;
    bool teardownReady_ = false, cleanupQueued_ = false;
    void markTeardownReady();
    void scheduleDeferredCleanup();
    static void deferredCleanup(thread_call_param_t, thread_call_param_t);

    static IOReturn gated(OSObject *, void *, void *, void *, void *);
    static void usbCompletion(void *, void *, IOReturn, uint32_t);
    static void completionAction(OSObject *, IOInterruptEventSource *, int);
    static void scanAction(OSObject *, IOTimerEventSource *);
    static void calibAction(OSObject *, IOTimerEventSource *);
    static void watchdogAction(OSObject *, IOTimerEventSource *);
    static RTWUSBController *owner(void *);
    static uint8_t read1(void *, uint16_t);
    static uint16_t read2(void *, uint16_t);
    static uint32_t read4(void *, uint16_t);
    static void write1(void *, uint16_t, uint8_t);
    static void write2(void *, uint16_t, uint16_t);
    static void write4(void *, uint16_t, uint32_t);
    static void delayUS(void *, uint32_t);
    static int writeRegion(void *, uint16_t, const uint8_t *, size_t);
    static int ioError(void *);
    static int busAllocate(void *), busInitialize(void *), busBusy(void *);
    static void busStop(void *), nextScan(void *), cancelScan(void *);
    static void nextCalibration(void *), cancelCalibration(void *), waitAsync(void *);
    static int transmit(void *, mbuf_t, ieee80211_node *);
    static int stateTransition(ieee80211com *, ieee80211_state, int);
    /* RTWLinkLog: the last 16 link events (deauth/disassoc received, SA
     * Query, EAPOL key messages, state changes), to see what led to a drop. */
    struct LinkEvent { uint64_t ms; int32_t a, b; uint8_t ev; };
    LinkEvent linkLog_[16] {};
    uint32_t diagTicks_=0;
    uint32_t linkLogCount_ = 0;
    bool linkLogDirty_ = false;
    static void linkEvent(ieee80211com *, int, int);
    void recordLink(uint8_t ev, int a, int b);
    void publishLinkLog();
    /* RTWIdleDiag / RTWIdleLog (measurement build): what the radio does while
     * no network is joined. Published by its own 1 s timer, which keeps
     * running while the radio is off; no register reads. */
    IOTimerEventSource *idleDiagTimer_ = nullptr;
    static void idleDiagAction(OSObject *, IOTimerEventSource *);
    struct IdleEvent { uint64_t ms; int32_t a, b; uint8_t ev; };
    IdleEvent idleLog_[48] {};
    uint32_t idleLogCount_ = 0;
    bool idleLogDirty_ = false;
    void recordIdle(uint8_t ev, int a, int b);
    void publishIdleDiag();
    uint64_t idScanReq_ = 0, idScanBegun_ = 0, idScanDone_ = 0, idRadioUp_ = 0, idRadioDown_ = 0;
    uint64_t idPark_ = 0, idParkOk_ = 0, idStatusScan_ = 0, idStatusIdle_ = 0, idStatusOther_ = 0;
    uint64_t idTx_[6] {};
    uint8_t idTxClass_ = 0xff;
    uint64_t idTxRun_ = 0;
    IOReturn radioScanStartInner(const uint32_t *, const uint32_t *);
    /* AirDrop hold mode: while no network is joined and no sweep runs, the
     * radio is reported idle and parked on AirLayer's AWDL channel. A scan
     * request first lets AWDL frames already on the bus finish. */
    bool holdIdle88() const;
    uint32_t txInFlight88() const;
    bool holdScanPending_ = false;
    uint64_t holdScanWaitStartMS_ = 0;
    IOTimerEventSource *holdScanTimer_ = nullptr;
    static void holdScanAction(OSObject *, IOTimerEventSource *);
    uint64_t idHoldDeferred_ = 0, idHoldDrainTimeouts_ = 0, idParkBusyTx_ = 0, idHoldUnpause_ = 0;
    int holdUnpause88();
    uint32_t lastNotReadyUsb_ = 0xffffffffU;
    /* Networks heard (beacon/probe response) and when; while unassociated a
     * network not heard in the last completed sweep is no longer listed, so
     * airportd sees it vanish and, when it returns, reappear (auto-join). */
    struct HeardBss { uint8_t bssid[6]; uint64_t ms; };
    HeardBss heard_[128] {};
    uint64_t sweepStartMs_ = 0, lastSweepStartMs_ = 0, idStaleHidden_ = 0;
    void noteHeard(const uint8_t *mpdu, size_t length);
    /* Scan back-ops (RTL_RADIO_SCAN_BACKOP) while unassociated and an AWDL
     * peer is around: every few scan channels the radio returns to the
     * parked channel for a short window, so AirDrop survives a sweep. */
    bool backop_ = false, backopEnding_ = false;
    uint8_t backopChannels_ = 0;
    uint64_t backopEndAtMs_ = 0, backopWaitStartMs_ = 0, lastAwdlRxMs_ = 0;
    struct ieee80211_channel *backopSavedChan_ = nullptr;
    uint64_t idBackops_ = 0, idBackopDrainWaits_ = 0;
    bool awdlPeerAround88() const;
    /* Scan pause while an AirDrop exchange is running and the Mac is
     * unassociated: scan requests are answered from the current list for up
     * to 20 s, so the radio stays on the AWDL channel (2026-12-21 v6 test:
     * with back-ops alone AirDrop got ~15 % airtime, a send waited 21 s). */
    uint64_t awdlDataBucketMs_ = 0, awdlBusyMs_ = 0, scanPauseStartMs_ = 0;
    uint32_t awdlDataBucket_ = 0, scanPauseRun_ = 0;
    uint64_t idScanPaused_ = 0, idAwdlData_ = 0;
    bool lastScanPaused_ = false;
    void noteAwdlData88();
    void noteAwdlResend88(const rtw_rx_packet&p);
    static uint64_t nowUS88();
    bool awdlBusy88() const;
    uint8_t bootRegd88();       /* boot-arg rtwregd, else world */
    /* Join scan order: 1 = this round is the known channel only, 2 = the
     * next round (or the rest of this one) covers hotspot-type channels only,
     * 0 = net80211's full sweep. A miss on the known channel cost a full
     * 9 s sweep and airportd gave up after ~10 s (2026-12-21 replug). */
    uint8_t joinScanStage_ = 0;
    bool joinNarrowPending_ = false;
    void joinRoundDone88();
    int narrowJoinScan88();
    bool backopStep88();
    void backopAbort88();
    bool unheardSinceSweep(const uint8_t *bssid) const;
    IOReturn radioSetChannelInner(const uint32_t *);
    void sendLeaveDeauth();
    static int scanComplete(ieee80211com *);
    void observeScanTransition(ieee80211_state,ieee80211_state,unsigned,int);

    bool discoverUSB();
    void reportStartStage(const char *, IOReturn = kIOReturnSuccess);
    IOReturn initializePlatform();
    IOReturn enableStation();
    void quiesce(bool eraseProfile);
    void shutdownPlatform();
    void closeUSBProvider();
    void releasePlatform();
    void eraseProfile();
    void fault(IOReturn);
    uint32_t readRegister(uint16_t, uint8_t);
    int writeRegister(uint16_t, uint8_t, uint32_t);
    int vendorRequest(bool, uint16_t, uint8_t *, size_t);
    int allocateTransfers();
    void freeTransfers();
    int submit(unsigned, IOUSBHostPipe *, uint32_t);
    bool beginRXRecovery(IOReturn);
    void advanceRXRecovery();
    void failRXRecovery(bool exhausted = false);
    void publishRXRecoveryDiagnostics();
    void recordCompletion(Transfer *, IOReturn, uint32_t, uint32_t);
    IOCommandGate *copyGate(IOWorkLoop **);
    static uint64_t nowMS();
    void publishCalibrationDiagnostics();
    bool associatedBeacon(const uint8_t *, size_t) const;
    void drainCompletions(bool);
    void serviceTXOutputQueue();
    void abortTransfers();
    void receive(const uint8_t *, size_t);
    void updateFirmwareRSSI(const rtw_rx_packet &, int, unsigned);
    void publishDiagnosticCounter(const char *, uint64_t);
    void publishDiagnostics();
    void publishRXCounters();
    IOReturn radioNotReady(const char *request);
    void radioStarted();
    char radioNotReadyText_[200]{};
    uint32_t radioNotReadyCount_ = 0;
    void publishRateControlDiagnostics();
    void publishScanDiagnostics();
    void publishWpaDiagnostics();
    void observeReceivedRate(const rtw_rx_packet &);
    void publishPerformanceDiagnostics();
    void resetWpaRecovery();
    void cancelWpaRecovery();
    void wpaStateChanged(ieee80211_state);
    void advanceWpaRecovery();
    void publishWpaRecoveryDiagnostics();
    int sendFrame(mbuf_t, ieee80211_node *);
    void resetRateControl();
    void handleTxReport(const uint8_t *, size_t);
    void chooseRateControl();
    bool hasFreeTX() const;
    bool authorized() const;
    uint32_t supported5GHzFlags() const;
    bool permitsDFSChannelByCountry(uint8_t) const;
    int16_t factoryDFSChannelLimitMBM(uint8_t) const;
    IOReturn handleControl(ControlCall *);
    void status(RTWControlStatus *);
    void scanResults(RTWControlScanResults *);
    void channelMap(RTWControlChannelMap *) const;
    /* RTL radio ABI (rtw/RTLRadioABI.h): the surface an IO80211 layer kext
     * drives through callPlatformFunction. Runs on the controller gate. */
    rtl_radio_rx_fn radioDataHook_ = nullptr;
    void *radioDataHookCtx_ = nullptr;
    rtl_radio_awdl_rx_fn radioAwdlHook_ = nullptr;
    void *radioAwdlHookCtx_ = nullptr;
    bool radioABIAdmits() const;
    void radioABIEntry(RadioABICall *);
    IOReturn dispatchRadioABI(const char *, void *, void *);
    IOReturn radioScanStart(const uint32_t *, const uint32_t *);
    void radioScanCopy(struct rtl_radio_bss *, uint32_t *);
    /* Networks from earlier scans. net80211 purges every node but the BSS
     * each IEEE80211_CACHE_WAIT (30 s) while associated, so without this the
     * Wi-Fi menu lists only the current network once connected. */
    static constexpr uint32_t kScanCacheMax = 48;
    static constexpr uint64_t kScanCacheAgeMs = 600000;
    struct rtl_radio_bss *scanCache_ = nullptr;
    uint64_t scanCacheMs_[kScanCacheMax]{};
    struct rtl_radio_bss *scanScratch_ = nullptr;
    void scanCacheSnapshot();
    void radioChannels(struct rtl_radio_chan *, uint32_t *);
    void radioStatus(struct rtl_radio_status *);
    IOReturn radioJoin(struct rtl_radio_join *);
    IOReturn radioLeave();
    IOReturn radioTx(mbuf_t);
    IOReturn radioTx80211(const uint8_t *, uint32_t *);
    IOReturn radioDataHook(rtl_radio_rx_fn, void *);
    IOReturn radioSetChannel(const uint32_t *);
    IOReturn radioAwdlOffch(const uint32_t *);
    IOReturn radioAwdlRate(const uint32_t *);
    IOReturn radioAwdlTxStat(struct rtl_radio_awdl_txstat *);
    IOReturn radioAwdlPort(const uint8_t *mac);
    IOReturn radioTx80211Inner(const uint8_t *frame, uint32_t *len);
    void publishOffchDiag(bool force);
    struct { uint64_t out, back, outFail, recovered, latched, coexFail; } radioOffchDiag_{};
    void publishAwdlTxDiag(bool force);
    struct {
        uint64_t calls, ok, fail;
        uint32_t lastErr, lastFailBits, lastSlotCh, lastPhyCh, lastPhyReady, lastBssCh;
        uint32_t lastRadioState, lastPending, lastLen;
    } radioTxDiag_{};
    int apply88AwdlPort(bool on);
    int awdl88Rcr();
    bool radioAwdlPort_ = false;                /* port 1 ad-hoc on the AWDL BSSID */
    bool testNoAap_ = false;                    /* boot-arg rtwaap=0: never set RCR_AAP */
    bool testNoP1Bcn_ = false;                  /* boot-arg rtwp1bcn=0: leave port 1 function off */
    bool testNoRxFilter_ = false;               /* boot-arg rtwrxfilter=0: v1.0.10 RX admission */
    uint8_t radioAwdlPortMac_[6]{};             /* awdl0's MAC for REG_MACID1 */
    void radioAwdlNullFrame(uint8_t);
    uint16_t radioNextSeq_ = 0;
    /* AWDL off-channel state (see RTLRadioABI.h semantics) */
    uint32_t radioIdleChannel_ = 0;             /* parked channel while IDLE */
    rtw88_station_operating radioOffchSaved_{}; /* BSS operating state during a slot */
    uint64_t awdlRxFrames_ = 0;                  /* AWDL-BSSID frames handed to the AirLayer hook */
    /* Diagnostic: unicast QoS data from an AWDL peer that it sent again
     * after we received it (it missed the hardware ACK/BlockAck). */
    struct AwdlResendDiag {
        uint64_t uni, uniAgg, retry, resend, resendAgg, pol[4], chanLt5, chanLt20, txLt1, txLt5, offch;
        uint64_t allChanLt5, allTxLt1;
        uint64_t rsRate[6], allRate[6], rsBw[4], allBw[4];  /* cck ofdm6-9 ofdm12-24 ofdm36+ ht vht; 20/40/80/other */
        uint16_t ring[64]; uint32_t ringN; uint8_t ta[6];
        uint32_t lastTs; uint8_t lastTa[6]; bool lastValid;
    } awdlRs_{};
    uint64_t lastChanUs_ = 0, lastTxSubmitUs_ = 0;
    int8_t awdlRxRssi_ = 0;
    uint8_t awdlRxCh_ = 0;
    void publishAwdlRxDiag();
    bool radioOffchCalibrated_ = false;          /* the BSS channel was calibrated when the slot began */
    uint8_t radioOffchState_ = 0;               /* 0 = none, 1 = AWDL slot active */
    uint8_t radioOffchChannel_ = 0;             /* channel the PHY sits on during the slot */
    uint32_t radioAwdlRate_ = 0;                /* TX descriptor rate index, 0 = fixed 12 Mb/s */
    /* Bench diagnostics: errno + failing step of the last offch request
     * (1 coex band switch, 2 tune-to-AWDL, 3 restore coex, 4 restore tune). */
    int radioOffchLastErr_ = 0;
    uint8_t radioOffchLastStep_ = 0;
    struct rtl_radio_awdl_txstat radioAwdlTxStat_{};
    uint8_t radioAwdlTag_ = 0xfc;               /* TX-status tag, masked 0xfc like the SMPS tags */
    void radioLinkRefresh();
};
