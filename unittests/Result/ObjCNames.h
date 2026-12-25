/* Included first by the result-Header-objective-c(++) ctests: the names that
 * <objc/objc.h> declares, which a program that includes Result.h from
 * Objective-C may have, so that the header must not use them. Spelled here,
 * not included, as off Apple there may be no <objc/objc.h>. id, Class and SEL
 * are built into the language.
 */
typedef signed char BOOL;
typedef id (*IMP)(id, SEL, ...);
#define YES ((BOOL)1)
#define NO ((BOOL)0)
#define nil ((id)0)
#define Nil ((Class)0)
