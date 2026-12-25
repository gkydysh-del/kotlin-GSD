/* ======================================================================
 *  main.c : المشغل الرئيسي لمترجم Kotlin
 *  lexer -> parser (+ symbol table) -> semantic analysis -> 3AC -> <source name>.3AC
 * ====================================================================== */
#include <stdio.h>              /* مكتبة الإدخال والإخراج */
#include <stdlib.h>             /* المكتبة القياسية */
#include <string.h>             /* فيها strrchr و strlen */

#include "ast.h"                /* شجرة البناء المجردة */
#include "symbol_table.h"       /* جدول الرموز */
#include "semantics.h"          /* التحليل الدلالي */
#include "ir_generator.h"       /* توليد الكود الوسيط */

/* من ملفي parser.y و lexer.l */
extern int   yyparse(void);     /* دالة المحلل النحوي */
extern FILE *yyin;              /* الملف اللي يقرا منه المحلل اللغوي */
void print_identifier_table(void);      /* المحلل اللغوي: طباعة المعرفات بدون تكرار */

int main(int argc, char **argv) {       /* نقطة بداية البرنامج */
    if (argc < 2) {                     /* لو المستخدم ما عطاش اسم ملف */
        fprintf(stderr, "Usage: %s <sourcefile.kt>\n", argv[0]);   /* نوريه طريقة التشغيل */
        return 1;                       /* خروج بخطأ */
    }                                   /* نهاية الشرط */

    FILE *file = fopen(argv[1], "r");   /* نفتح ملف المصدر للقراءة */
    if (!file) {                        /* لو ما انفتحش */
        perror("Cannot open input file");   /* نطبع سبب الخطأ */
        return 1;                       /* خروج بخطأ */
    }                                   /* نهاية الشرط */

    /* test.kt -> test.3AC (فيه كود 3AC بس، باش يقدر المفسر يحمله) */
    char output_file[4096];             /* اسم ملف الإخراج */
    char *dot = strrchr(argv[1], '.');          /* آخر نقطة = بداية الامتداد */
    char *slash = strrchr(argv[1], '/');        /* آخر شرطة مائلة = نهاية مسار المجلد */
    int len = (dot && (!slash || dot > slash)) ? (int)(dot - argv[1])   /* لو النقطة في اسم الملف ناخذ اللي قبلها */
                                               : (int)strlen(argv[1]);  /* وإلا ناخذ الاسم كامل */
    snprintf(output_file, sizeof output_file, "%.*s.3AC", len, argv[1]);   /* نركب الاسم مع .3AC */
    remove(output_file);                        /* نمسح النتيجة القديمة باش ما تقعدش لو فشل التشغيل */

    init_symbol_table();                /* نجهز جدول الرموز */
    yyin = file;                        /* نوجه المحلل اللغوي للملف */
    int result = yyparse();             /* نبدو التحليل، 0 معناها نجح */
    fclose(file);                       /* نسكر الملف */

    if (result == 0) {                  /* لو التحليل النحوي نجح */
        printf("Parsing completed successfully.\n");   /* رسالة نجاح */
    } else {                            /* لو فشل */
        printf("Parsing failed.\n");    /* رسالة فشل */
    }                                   /* نهاية الشرط */

    resolve_pending_references();   /* فحص المراجع المسبقة والأسماء غير المعرفة */
    if (result == 0 && ast_root)    /* لو التحليل نجح والشجرة موجودة */
        check_semantics(ast_root);  /* فحص الأنواع (ويعبي الأنواع المستنتجة) */

    print_identifier_table();       /* المحلل اللغوي: جدول المعرفات      */
    print_symbol_table();           /* المحلل النحوي: جدول الرموز بالنطاقات */

    if (result == 0 && ast_root) {  /* لو عندنا شجرة صحيحة */
        printf("Semantic errors: %d, warnings: %d\n", semantic_errors, semantic_warnings);   /* عدد الأخطاء والتحذيرات */

        printf("\n================ Abstract Syntax Tree ================\n");   /* عنوان الشجرة */
        ast_print(ast_root, 0);     /* نطبع الشجرة من الجذر */

        Generate_IR(ast_root);      /* نولد الكود الوسيط 3AC */
        optimize_all_ir();          /* نحسن الكود */
        print_ir_to_stdout();       /* نطبعه على الشاشة */
        print_ir_to_file(output_file);   /* نحفظه في الملف */
        free_ir_lists();            /* نحرر ذاكرة الكود الوسيط */
    } else {                        /* لو التحليل فشل */
        printf("Semantic errors: %d, warnings: %d\n", semantic_errors, semantic_warnings);   /* نطبع العدادات بس */
    }                               /* نهاية الشرط */

    ast_free(ast_root);             /* نحرر ذاكرة الشجرة */
    return result;                  /* نرجع نتيجة التحليل النحوي */
}                                   /* نهاية الدالة الرئيسية */