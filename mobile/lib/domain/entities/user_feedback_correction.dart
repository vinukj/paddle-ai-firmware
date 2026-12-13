/// User correction/feedback for a detected candidate event.
/// Stored separately from raw observations; never treated as auto ground truth.
class UserFeedbackCorrection {
  const UserFeedbackCorrection({
    required this.candidateEventKey,
    required this.originalPrediction,
    required this.correctedLabel,
    required this.createdAt,
    this.reason,
    this.confidence, // user-stated confidence 0..1 if provided
    this.isGroundTruth = false, // explicit; default false
  });

  final String candidateEventKey;
  final String originalPrediction;
  final String correctedLabel;
  final DateTime createdAt;
  final String? reason;
  final double? confidence;
  final bool isGroundTruth;

  Map<String, Object?> toJson() => <String, Object?>{
        'candidateEventKey': candidateEventKey,
        'originalPrediction': originalPrediction,
        'correctedLabel': correctedLabel,
        'createdAtMs': createdAt.millisecondsSinceEpoch,
        'reason': reason,
        'confidence': confidence,
        'isGroundTruth': isGroundTruth,
      };

  static UserFeedbackCorrection fromJson(Map<String, dynamic> json) {
    return UserFeedbackCorrection(
      candidateEventKey: json['candidateEventKey'] as String,
      originalPrediction: json['originalPrediction'] as String,
      correctedLabel: json['correctedLabel'] as String,
      createdAt: DateTime.fromMillisecondsSinceEpoch(
        (json['createdAtMs'] as num).toInt(),
      ),
      reason: json['reason'] as String?,
      confidence: (json['confidence'] as num?)?.toDouble(),
      isGroundTruth: json['isGroundTruth'] as bool? ?? false,
    );
  }
}
