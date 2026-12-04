import 'package:flutter/material.dart';
import 'package:google_fonts/google_fonts.dart';

class ApexTheme {
  static const bgObsidian = Color(0xFF09080E);
  static const surfaceCard = Color(0xFF14121E);
  static const surfaceElevated = Color(0xFF1B1827);
  static const textHeader = Color(0xFFFAF5FF);
  static const textBody = Color(0xFFA78BFA);
  static const accentPrimary = Color(0xFF9D4EDD);
  static const accentSecondary = Color(0xFF00F5D4);
  static const border = Color(0x14FFFFFF);

  static const gradient = LinearGradient(
    colors: [accentPrimary, accentSecondary],
    begin: Alignment.topLeft,
    end: Alignment.bottomRight,
  );

  static ThemeData dark() {
    final base = ThemeData.dark(useMaterial3: true);
    return base.copyWith(
      scaffoldBackgroundColor: bgObsidian,
      colorScheme: const ColorScheme.dark(
        primary: accentPrimary,
        secondary: accentSecondary,
        surface: surfaceCard,
        onSurface: textHeader,
        onPrimary: bgObsidian,
      ),
      textTheme: base.textTheme.copyWith(
        headlineLarge: GoogleFonts.unbounded(color: textHeader, fontWeight: FontWeight.w800, letterSpacing: -0.5),
        headlineMedium: GoogleFonts.unbounded(color: textHeader, fontWeight: FontWeight.w700, letterSpacing: -0.3),
        titleLarge: GoogleFonts.spaceGrotesk(color: textHeader, fontWeight: FontWeight.w700),
        titleMedium: GoogleFonts.spaceGrotesk(color: textHeader, fontWeight: FontWeight.w600),
        labelLarge: GoogleFonts.jetBrainsMono(color: textHeader, fontWeight: FontWeight.w700),
        bodyMedium: GoogleFonts.plusJakartaSans(color: textBody),
        bodySmall: GoogleFonts.plusJakartaSans(color: textBody),
        bodyLarge: GoogleFonts.plusJakartaSans(color: textBody),
      ),
      appBarTheme: AppBarTheme(
        backgroundColor: bgObsidian,
        foregroundColor: textHeader,
        elevation: 0,
        titleTextStyle: GoogleFonts.unbounded(color: textHeader, fontSize: 18, fontWeight: FontWeight.w700),
      ),
      cardTheme: CardThemeData(
        color: surfaceCard,
        elevation: 0,
        shape: RoundedRectangleBorder(
          borderRadius: BorderRadius.circular(18),
          side: const BorderSide(color: border),
        ),
      ),
      navigationBarTheme: NavigationBarThemeData(
        backgroundColor: const Color(0xFF0F0D17),
        indicatorColor: accentPrimary.withValues(alpha: 0.2),
        labelTextStyle: WidgetStatePropertyAll(GoogleFonts.jetBrainsMono(fontSize: 11, color: textBody)),
      ),
      filledButtonTheme: FilledButtonThemeData(
        style: FilledButton.styleFrom(
          backgroundColor: accentPrimary,
          foregroundColor: bgObsidian,
          textStyle: GoogleFonts.jetBrainsMono(fontWeight: FontWeight.w700),
          shape: RoundedRectangleBorder(borderRadius: BorderRadius.circular(10)),
          padding: const EdgeInsets.symmetric(horizontal: 18, vertical: 14),
        ),
      ),
      outlinedButtonTheme: OutlinedButtonThemeData(
        style: OutlinedButton.styleFrom(
          foregroundColor: textHeader,
          side: const BorderSide(color: Color(0x33FFFFFF)),
          textStyle: GoogleFonts.jetBrainsMono(fontWeight: FontWeight.w600),
          shape: RoundedRectangleBorder(borderRadius: BorderRadius.circular(10)),
          padding: const EdgeInsets.symmetric(horizontal: 18, vertical: 14),
        ),
      ),
    );
  }
}

class ApexCard extends StatelessWidget {
  const ApexCard({super.key, required this.child, this.padding = const EdgeInsets.all(16)});
  final Widget child;
  final EdgeInsets padding;
  @override
  Widget build(BuildContext context) {
    return Container(
      decoration: BoxDecoration(
        color: ApexTheme.surfaceCard,
        borderRadius: BorderRadius.circular(18),
        border: Border.all(color: ApexTheme.border),
      ),
      child: Padding(padding: padding, child: child),
    );
  }
}

class ApexMetricValue extends StatelessWidget {
  const ApexMetricValue(this.value, {super.key, this.color, this.size = 22});
  final String value;
  final Color? color;
  final double size;
  @override
  Widget build(BuildContext context) {
    return Text(
      value,
      style: GoogleFonts.jetBrainsMono(
        color: color ?? ApexTheme.textHeader,
        fontSize: size,
        fontWeight: FontWeight.w700,
      ),
    );
  }
}

class ApexSectionLabel extends StatelessWidget {
  const ApexSectionLabel(this.text, {super.key});
  final String text;
  @override
  Widget build(BuildContext context) {
    return Text(text.toUpperCase(),
        style: GoogleFonts.jetBrainsMono(
          color: ApexTheme.textBody,
          fontSize: 11,
          fontWeight: FontWeight.w700,
          letterSpacing: 1.2,
        ));
  }
}
