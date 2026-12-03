/// Player profile entity (§7). Gender optional; not required for racket analytics.
class Player {
  const Player({
    required this.id,
    this.displayName,
    required this.dominantHand,
    this.sports = const [],
    this.skillLevelOrGoal,
    this.unitPreference,
  });

  final String id;
  final String? displayName;
  final String dominantHand; // TODO(domain): enum/value object.
  final List<String> sports;
  final String? skillLevelOrGoal;
  final String? unitPreference;
  // Optional consented fields only if needed: age/height/weight. Do not add by default.
}
