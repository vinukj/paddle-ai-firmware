/// User correction/feedback (§7, §8). Stored separately; not auto ground truth.
class UserFeedback {
  const UserFeedback({
    required this.candidateEventKey,
    required this.originalPrediction,
    required this.correctedLabel,
    required this.createdAt,
    this.reason,
  });

  final String candidateEventKey;
  final String originalPrediction;
  final String correctedLabel;
  final DateTime createdAt;
  final String? reason;
}
