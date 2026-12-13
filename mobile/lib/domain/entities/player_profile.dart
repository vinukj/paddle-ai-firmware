/// Player profile (CourtAxis-style, real/optional only).
/// No synthetic defaults: optional fields are null when unknown.
class PlayerProfile {
  const PlayerProfile({
    required this.id,
    this.displayName,
    this.dominantHand,
    this.sports = const <String>[],
    this.skillLevelOrGoal,
    this.unitPreference,
    this.ageYears,
    this.heightCm,
    this.weightKg,
    this.profileCompleteness, // 0..1 measured from provided fields
  });

  final String id;
  final String? displayName;
  final String? dominantHand; // e.g. left/right/unknown
  final List<String> sports;
  final String? skillLevelOrGoal;
  final String? unitPreference;
  final int? ageYears;
  final double? heightCm;
  final double? weightKg;
  final double? profileCompleteness;

  /// Deterministic completeness score from real provided fields only.
  static double computeCompleteness({
    String? displayName,
    String? dominantHand,
    List<String> sports = const [],
    String? skillLevelOrGoal,
    String? unitPreference,
    int? ageYears,
    double? heightCm,
    double? weightKg,
  }) {
    final checks = <bool>[
      displayName != null && displayName.trim().isNotEmpty,
      dominantHand != null && dominantHand.trim().isNotEmpty,
      sports.isNotEmpty,
      skillLevelOrGoal != null && skillLevelOrGoal.trim().isNotEmpty,
      unitPreference != null && unitPreference.trim().isNotEmpty,
      ageYears != null,
      heightCm != null,
      weightKg != null,
    ];
    final done = checks.where((e) => e).length;
    return done / checks.length;
  }

  PlayerProfile copyWith({
    String? id,
    String? displayName,
    String? dominantHand,
    List<String>? sports,
    String? skillLevelOrGoal,
    String? unitPreference,
    int? ageYears,
    double? heightCm,
    double? weightKg,
    double? profileCompleteness,
  }) {
    return PlayerProfile(
      id: id ?? this.id,
      displayName: displayName ?? this.displayName,
      dominantHand: dominantHand ?? this.dominantHand,
      sports: sports ?? this.sports,
      skillLevelOrGoal: skillLevelOrGoal ?? this.skillLevelOrGoal,
      unitPreference: unitPreference ?? this.unitPreference,
      ageYears: ageYears ?? this.ageYears,
      heightCm: heightCm ?? this.heightCm,
      weightKg: weightKg ?? this.weightKg,
      profileCompleteness: profileCompleteness ?? this.profileCompleteness,
    );
  }

  Map<String, Object?> toJson() => <String, Object?>{
        'id': id,
        'displayName': displayName,
        'dominantHand': dominantHand,
        'sports': sports,
        'skillLevelOrGoal': skillLevelOrGoal,
        'unitPreference': unitPreference,
        'ageYears': ageYears,
        'heightCm': heightCm,
        'weightKg': weightKg,
        'profileCompleteness': profileCompleteness,
      };

  static PlayerProfile fromJson(Map<String, dynamic> json) {
    return PlayerProfile(
      id: json['id'] as String,
      displayName: json['displayName'] as String?,
      dominantHand: json['dominantHand'] as String?,
      sports: (json['sports'] as List?)?.cast<String>() ?? const <String>[],
      skillLevelOrGoal: json['skillLevelOrGoal'] as String?,
      unitPreference: json['unitPreference'] as String?,
      ageYears: (json['ageYears'] as num?)?.toInt(),
      heightCm: (json['heightCm'] as num?)?.toDouble(),
      weightKg: (json['weightKg'] as num?)?.toDouble(),
      profileCompleteness: (json['profileCompleteness'] as num?)?.toDouble(),
    );
  }
}
