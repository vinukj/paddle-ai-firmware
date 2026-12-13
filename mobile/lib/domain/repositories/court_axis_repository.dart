import '../entities/device_hardware_state.dart';
import '../entities/pending_device_session.dart';
import '../entities/player_profile.dart';
import '../entities/racket_calibration.dart';
import '../entities/session_summary.dart';
import '../entities/user_feedback_correction.dart';

/// Local persistence for CourtAxis-style real app records.
/// All records are real/optional; no synthetic data.
abstract interface class CourtAxisRepository {
  Future<void> savePlayerProfile(PlayerProfile profile);
  Future<PlayerProfile?> getPlayerProfile(String id);
  Future<List<PlayerProfile>> listPlayerProfiles();

  Future<void> saveDeviceHardwareState(DeviceHardwareState state);
  Future<DeviceHardwareState?> getDeviceHardwareState(String deviceId);

  Future<void> saveRacketCalibration(RacketCalibration calibration);
  Future<RacketCalibration?> getRacketCalibration(String calibrationId);
  Future<List<RacketCalibration>> listRacketCalibrations({String? deviceId});

  Future<void> saveUserFeedbackCorrection(UserFeedbackCorrection correction);
  Future<List<UserFeedbackCorrection>> listUserFeedbackCorrections(
    String candidateEventKey,
  );

  Future<void> savePendingDeviceSession(PendingDeviceSession pending);
  Future<PendingDeviceSession?> getPendingDeviceSession(
    String deviceId,
    String sessionUuid,
  );
  Future<List<PendingDeviceSession>> listPendingDeviceSessions({String? deviceId});

  Future<void> saveSessionSummary(SessionSummary summary);
  Future<SessionSummary?> getSessionSummary(String sessionUuid);
}
