/// Explicit analysis placeholder for fields that are NOT real/measured.
/// This prevents fake ML/HR/UWB/ball-outcome claims from leaking into UI.
enum AnalysisFieldAvailability { measured, proxy, unknown, unavailable, notSupported }

class AnalysisFieldState {
  const AnalysisFieldState({
    required this.name,
    required this.availability,
    required this.reason,
    this.value,
    this.unit,
    this.evidenceLabel,
  });

  final String name;
  final AnalysisFieldAvailability availability;
  final String reason;
  final Object? value;
  final String? unit;
  final String? evidenceLabel; // e.g. measured/proxy/unknown

  Map<String, Object?> toJson() => <String, Object?>{
        'name': name,
        'availability': availability.name,
        'reason': reason,
        'value': value,
        'unit': unit,
        'evidenceLabel': evidenceLabel,
      };
}

/// Placeholder analysis record for a candidate event.
/// Stroke class / HR / UWB / ball outcome are explicitly unavailable.
class EventAnalysisPlaceholder {
  const EventAnalysisPlaceholder({
    required this.candidateEventKey,
    required this.strokeClassification,
    required this.heartRate,
    required this.uwbPosition,
    required this.ballOutcome,
    this.notes,
  });

  final String candidateEventKey;
  final AnalysisFieldState strokeClassification;
  final AnalysisFieldState heartRate;
  final AnalysisFieldState uwbPosition;
  final AnalysisFieldState ballOutcome;
  final String? notes;

  static EventAnalysisPlaceholder unavailableFor(String candidateEventKey) {
    return EventAnalysisPlaceholder(
      candidateEventKey: candidateEventKey,
      strokeClassification: const AnalysisFieldState(
        name: 'strokeClassification',
        availability: AnalysisFieldAvailability.unavailable,
        reason: 'No validated ML stroke-classification model is wired. Do not infer.',
        evidenceLabel: 'unknown',
      ),
      heartRate: const AnalysisFieldState(
        name: 'heartRate',
        availability: AnalysisFieldAvailability.notSupported,
        reason: 'No heart-rate sensor/data source in this capture path.',
        evidenceLabel: 'unknown',
      ),
      uwbPosition: const AnalysisFieldState(
        name: 'uwbPosition',
        availability: AnalysisFieldAvailability.notSupported,
        reason: 'No UWB positioning data source in this capture path.',
        evidenceLabel: 'unknown',
      ),
      ballOutcome: const AnalysisFieldState(
        name: 'ballOutcome',
        availability: AnalysisFieldAvailability.unavailable,
        reason: 'No validated ball-outcome ground truth or model. Do not infer.',
        evidenceLabel: 'unknown',
      ),
    );
  }

  Map<String, Object?> toJson() => <String, Object?>{
        'candidateEventKey': candidateEventKey,
        'strokeClassification': strokeClassification.toJson(),
        'heartRate': heartRate.toJson(),
        'uwbPosition': uwbPosition.toJson(),
        'ballOutcome': ballOutcome.toJson(),
        'notes': notes,
      };
}
