%locations   /* نفعلوا تتبع مواقع التوكنز (@1.first_line) */

%code requires {                 /* كود ينحط حتى في parser.tab.h */
    #include "ast.h"             /* تعريف عقد الشجرة */
    #include "symbol_table.h"    /* تعريف جدول الرموز */
}                                                         /* نهاية الكود */

%{                               /* بداية كود C */
#include <stdio.h>               /* الطباعة */
#include <stdlib.h>              /* الذاكرة والتحويلات */
#include <string.h>              /* دوال النصوص */
#include "semantics.h"           /* التحليل الدلالي */
#include "ir_generator.h"        /* توليد الكود الوسيط */

extern int yylex();              /* دالة الـ lexer: ترجع التوكن التالي */
extern int line_count;           /* رقم السطر من الـ lexer */
extern char* yytext;             /* نص التوكن الحالي */
extern FILE* yyin;               /* ملف الإدخال */

/* معرفة في الـ lexer: تطبع قائمة المعرفات */
void print_identifier_table(void);                        /* تصريح طباعة المعرفات */

void yyerror(const char *s);     /* دالة الإبلاغ عن أخطاء التحليل */

/* تحويل النوع لنص كامل ("String?" أو "List<Int>") للشجرة،
   لأن الأنواع الـ nullable والـ generic ما عندهاش ->name */
static char *type_str(Type *t) {                          /* دالة تحويل النوع لنص */
    if (!t) return NULL;                    /* ما فيش نوع */
    char buf[256];                          /* مخزن مؤقت */
    buf[0] = '\0';                          /* نبدوا بنص فاضي */
    type_to_string(t, buf, sizeof buf);     /* كتابة النوع فيه */
    return strdup(buf);                     /* إرجاع نسخة منه */
}                                                         /* نهاية الكود */

/* معاملات الدالة كشجرة (NODE_PARAM_LIST ثم NODE_PARAM)،
   int_val = 1 لو المعامل له قيمة افتراضية */
static ASTNode *params_to_ast(Symbol *ps, int line) {     /* دالة تحويل المعاملات لشجرة */
    ASTNode *list = ast_new_node(NODE_PARAM_LIST, line);    /* عقدة القائمة */
    for (Symbol *p = ps; p; p = p->next) {                  /* كل معامل */
        ASTNode *n = ast_new_node(NODE_PARAM, p->line);     /* عقدة المعامل */
        n->name = strdup(p->name);                          /* اسمه */
        n->type_name = type_str(p->type);                   /* نوعه */
        n->int_val = (p->flags & SEM_PARAM_DEFAULT) ? 1 : 0;   /* هل له قيمة افتراضية */
        ast_add_child(list, n);                             /* إضافته للقائمة */
    }                                                     /* نهاية الكود */
    return list;                                            /* إرجاع القائمة */
}                                                         /* نهاية الكود */
%}                               /* نهاية كود C */

%union {                         /* أنواع القيم اللي تحملها التوكنز والقواعد */
    char     *str;               /* نص */
    int       ival;      /* بتات المعدِّلات / علامة val أو var / علامة جسم الدالة */
    Type     *type;              /* نوع بيانات */
    TypeList *tlist;             /* قائمة أنواع */
    Symbol   *sym;               /* رمز */
    ASTNode  *ast;               /* عقدة شجرة */
}                                                         /* نهاية الكود */

/* ================= تعريف التوكنز ================= */
%printer { fprintf(yyo, "%s", $$ ? $$ : ""); } <str>   /* طباعة القيم النصية وقت التتبع */
%token <str> IDENTIFIER INT_CONST FLOAT_CONST CHAR_CONST STRING_LITERAL BOOL_CONST   /* توكنز لها قيمة نصية */

/* كلمات كوتلن المحجوزة */
%token KEYWORD_IMPORT KEYWORD_CLASS KEYWORD_INTERFACE KEYWORD_OBJECT KEYWORD_FUN      /* الاستيراد والتعريفات */
%token KEYWORD_VAL KEYWORD_VAR KEYWORD_IF KEYWORD_ELSE KEYWORD_WHEN                   /* المتغيرات والشروط */
%token KEYWORD_FOR KEYWORD_WHILE KEYWORD_DO KEYWORD_RETURN KEYWORD_BREAK KEYWORD_CONTINUE   /* الحلقات والقفز */
%token KEYWORD_TRY KEYWORD_CATCH KEYWORD_FINALLY KEYWORD_THROW KEYWORD_THIS           /* الاستثناءات و this */
%token KEYWORD_PACKAGE KEYWORD_IS KEYWORD_NOT_IS KEYWORD_AS OP_AS_SAFE                /* الحزمة وفحص النوع */
%token NULL_CONST KEYWORD_IN                                                          /* null و in */

/* المعدِّلات */
%token MOD_PUBLIC MOD_PRIVATE MOD_PROTECTED MOD_INTERNAL                /* الوصول */
%token MOD_ABSTRACT MOD_FINAL MOD_OPEN MOD_OVERRIDE                     /* الوراثة */
%token MOD_CONST MOD_LATEINIT MOD_ENUM MOD_SEALED MOD_DATA              /* خصائص وأنواع كلاسات */
%token MOD_INNER MOD_INLINE MOD_SUSPEND MOD_OPERATOR                    /* دوال وكلاسات */
%token MOD_VARARG MOD_ANNOTATION MOD_INFIX                              /* باقي المعدِّلات */

/* العمليات والرموز الخاصة */
%token OP_EQ OP_NOT_EQ OP_LE OP_GE OP_AND OP_OR                         /* المقارنة والمنطق */
%token OP_ARROW OP_SAFE_NAV OP_ELVIS OP_RANGE                           /* -> و ?. و ?: و .. */
%token OP_ADD_ASSIGN OP_SUB_ASSIGN OP_MUL_ASSIGN OP_DIV_ASSIGN OP_MOD_ASSIGN   /* الإسناد المركب */
%token OP_INCR OP_DECR                                                  /* ++ و -- */

/* أنواع القواعد (non-terminals) */
%type <ival>  modifiers modifier valVarOpt                        /* ترجع رقم */
%type <type>  type simpleType retTypeOpt typeAnnOpt               /* ترجع نوع */
%type <tlist> typeArgsOpt typeListOpt typeList                    /* ترجع قائمة أنواع */
%type <sym>   param paramList paramListOpt classParam classParamList   /* ترجع رموز */
%type <sym>   classParamListOpt primaryCtorOpt                    /* معاملات الباني */

%type <ast>   funBody initOpt defaultOpt                                  /* القواعد الجاية ترجع عقد شجرة */
%type <ast>   kotlinFile topLevelList declaration                         /* الملف والتعريفات */
%type <ast>   classDecl objectDecl funDecl propertyDecl                   /* أنواع التعريفات */
%type <ast>   classBodyOpt memberList                                     /* جسم الكلاس */
%type <ast>   block statements statement exprOpt iterationStatement controlBody   /* الجمل */
%type <ast>   expr assignmentExpr logicalOrExpr logicalAndExpr equalityExpr      /* التعبيرات */
%type <ast>   relationalExpr namedCheckExpr elvisExpr rangeExpr                  /* المقارنة والمدى */
%type <ast>   additiveExpr multiplicativeExpr asExpr unaryExpr postfixExpr primary   /* الحساب والأساسيات */
%type <ast>   argListOpt argList                                                 /* معاملات الاستدعاء */
%type <ast>   ifExpr whenExpr whenSubjectOpt whenEntries whenEntry whenCondList whenCond   /* if و when */
%type <ast>   tryExpr finallyBlock catchList catchClause                         /* try */

/* ================= الأولوية والتجميع (الأقل أولوية فوق) ================= */
%right '=' OP_ADD_ASSIGN OP_SUB_ASSIGN OP_MUL_ASSIGN OP_DIV_ASSIGN OP_MOD_ASSIGN   /* الإسناد من اليمين */
%left OP_OR                              /* أو */
%left OP_AND                             /* و */
%left OP_EQ OP_NOT_EQ                    /* المساواة */
%nonassoc LOWER_THAN_TYPE_SUFFIX   /* نوع بدون <..> أو .اسم */
%left '<' '>' OP_LE OP_GE                /* المقارنة */
%left KEYWORD_IN KEYWORD_IS KEYWORD_NOT_IS   /* in و is */
%left OP_ELVIS                           /* ?: */
%left OP_RANGE                           /* .. */
%left '+' '-'                            /* جمع وطرح */
%left '*' '/' '%'                        /* ضرب وقسمة وباقي */
%left KEYWORD_AS OP_AS_SAFE              /* تحويل النوع */
%left '.'                                                 /* أولوية النقطة */
%right UMINUS PREFIX POSTFIX             /* العمليات الأحادية */
%nonassoc LOWER_THAN_ELSE                /* أولوية وهمية لـ if بدون else */
%nonassoc KEYWORD_ELSE                   /* else أعلى، فترتبط بأقرب if */

%%   /* بداية قواعد النحو */

/* ================= 1) الملف والاستيراد ================= */
kotlinFile                                             /* قاعدة البداية */
    : packageHeaderOpt importList topLevelList         /* حزمة ثم استيراد ثم تعريفات */
        {                                                 /* بداية كود القاعدة */
            $$ = ast_new_node(NODE_PROGRAM, @1.first_line ? @1.first_line : 1);   /* عقدة البرنامج */
            if ($3) ast_add_child($$, $3);             /* إضافة التعريفات */
            ast_root = $$;                             /* هذا جذر الشجرة */
        }                                                 /* نهاية الكود */
    ;                                                     /* نهاية قاعدة  */

packageHeaderOpt                                       /* سطر package اختياري */
    : /* فاضي */
    | KEYWORD_PACKAGE qualifiedName ';'                   /* صيغة: KEYWORD_PACKAGE qualifiedName ';' */
    ;                                                     /* نهاية قاعدة  */

importList                                             /* صفر أو أكثر من import */
    : /* فاضي */
    | importList KEYWORD_IMPORT qualifiedName ';'         /* صيغة: importList KEYWORD_IMPORT qualifiedName ';' */
    ;                                                     /* نهاية قاعدة  */

qualifiedName                                          /* اسم بنقاط a.b.c */
    : IDENTIFIER                                       /* اسم واحد */
    | qualifiedName '.' IDENTIFIER                     /* تكملة بنقطة */
    ;                                                     /* نهاية قاعدة  */


topLevelList                                           /* تعريفات المستوى العام */
    : /* فاضي */
        { $$ = ast_new_node(NODE_DECL_LIST, 0); }      /* قائمة فاضية */
    | topLevelList declaration ';'                        /* صيغة: topLevelList declaration ';' */
        {                                                 /* بداية كود القاعدة */
            $$ = $1;                                   /* نفس القائمة */
            if ($2) ast_add_child($$, $2);             /* نضيفوا التعريف */
        }                                                 /* نهاية الكود */
    | topLevelList ';'   { $$ = $1; }                     /* تمرير النتيجة */
    ;                                                     /* نهاية قاعدة  */

declaration                                            /* أنواع التعريف */
    : classDecl     { $$ = $1; }                       /* كلاس أو واجهة */
    | objectDecl    { $$ = $1; }                       /* أوبجكت */
    | funDecl       { $$ = $1; }                       /* دالة */
    | propertyDecl  { $$ = $1; }                       /* متغير */
    ;                                                     /* نهاية قاعدة  */

/* ================= 2) المعدِّلات ================= */
modifiers                                              /* صفر أو أكثر */
    : /* فاضي */           { $$ = 0; }                 /* بدون معدِّلات */
    | modifiers modifier   { $$ = $1 | $2; }           /* نجمعوا البتات */
    ;                                                     /* نهاية قاعدة  */

modifier                                               /* كل كلمة لها بت */
    : MOD_PUBLIC     { $$ = MODF_PUBLIC; }             /* عام */
    | MOD_PRIVATE    { $$ = MODF_PRIVATE; }            /* خاص */
    | MOD_PROTECTED  { $$ = MODF_PROTECTED; }          /* محمي */
    | MOD_INTERNAL   { $$ = MODF_INTERNAL; }           /* داخل الموديول */
    | MOD_ABSTRACT   { $$ = MODF_ABSTRACT; }           /* مجرد */
    | MOD_FINAL      { $$ = MODF_FINAL; }              /* نهائي */
    | MOD_OPEN       { $$ = MODF_OPEN; }               /* قابل للوراثة */
    | MOD_OVERRIDE   { $$ = MODF_OVERRIDE; }           /* إعادة تعريف */
    | MOD_CONST      { $$ = MODF_CONST; }              /* ثابت */
    | MOD_LATEINIT   { $$ = MODF_LATEINIT; }           /* تهيئة متأخرة */
    | MOD_ENUM       { $$ = MODF_ENUM; }               /* تعداد */
    | MOD_SEALED     { $$ = MODF_SEALED; }             /* وراثة مقيدة */
    | MOD_DATA       { $$ = MODF_DATA; }               /* كلاس بيانات */
    | MOD_INNER      { $$ = MODF_INNER; }              /* داخلي */
    | MOD_INLINE     { $$ = MODF_INLINE; }             /* مضمنة */
    | MOD_SUSPEND    { $$ = MODF_SUSPEND; }            /* قابلة للتعليق */
    | MOD_OPERATOR   { $$ = MODF_OPERATOR; }           /* عملية */
    | MOD_VARARG     { $$ = MODF_VARARG; }             /* معاملات متغيرة العدد */
    | MOD_ANNOTATION { $$ = MODF_ANNOTATION; }         /* توصيف */
    | MOD_INFIX      { $$ = MODF_INFIX; }              /* بين طرفين */
    ;                                                     /* نهاية قاعدة  */

/* ================= 3) الكلاس والواجهة والأوبجكت ================= */
classDecl                                                 /* قاعدة: تعريف كلاس أو واجهة */
    : modifiers KEYWORD_CLASS IDENTIFIER primaryCtorOpt     /* class اسم (الباني) */
        {                                                 /* بداية كود القاعدة */
            set_decl_line(@3.first_line);                   /* سطر التعريف */
            insert_symbol($3, create_base_type($3, NULL), SYM_CLASS, $1);   /* تسجيل الكلاس */
            enter_class_scopes($3, $4);                     /* فتح نطاقات الكلاس */
        }                                                 /* نهاية الكود */
      superTypesOpt classBodyOpt                            /* الوراثة والجسم */
        {                                                 /* بداية كود القاعدة */
            leave_class_scopes();                           /* إغلاق النطاقات */
            $$ = ast_new_node(NODE_CLASS_DECL, @3.first_line);   /* عقدة الكلاس */
            $$->name = strdup($3);                          /* اسمه */
            if ($7) ast_add_child($$, $7);                  /* جسمه */
        }                                                 /* نهاية الكود */
    | modifiers KEYWORD_INTERFACE IDENTIFIER                /* interface اسم */
        {                                                 /* بداية كود القاعدة */
            set_decl_line(@3.first_line);                   /* سطر التعريف */
            insert_symbol($3, create_base_type($3, NULL), SYM_INTERFACE, $1);   /* تسجيلها */
            enter_scope(SCOPE_CLASS, $3);                   /* فتح نطاقها */
        }                                                 /* نهاية الكود */
      superTypesOpt classBodyOpt                            /* الوراثة والجسم */
        {                                                 /* بداية كود القاعدة */
            leave_scope();                                  /* إغلاق النطاق */
            $$ = ast_new_node(NODE_INTERFACE_DECL, @3.first_line);   /* عقدة الواجهة */
            $$->name = strdup($3);                          /* اسمها */
            if ($6) ast_add_child($$, $6);                  /* جسمها */
        }                                                 /* نهاية الكود */
    ;                                                     /* نهاية قاعدة تعريف كلاس أو واجهة */

objectDecl                                                /* قاعدة: تعريف object */
    : modifiers KEYWORD_OBJECT IDENTIFIER                   /* object اسم */
        {                                                 /* بداية كود القاعدة */
            set_decl_line(@3.first_line);                   /* سطر التعريف */
            insert_symbol($3, create_base_type($3, NULL), SYM_OBJECT, $1);   /* تسجيله */
            enter_scope(SCOPE_CLASS, $3);                   /* فتح نطاقه */
        }                                                 /* نهاية الكود */
      superTypesOpt classBodyOpt                            /* الوراثة والجسم */
        {                                                 /* بداية كود القاعدة */
            leave_scope();                                  /* إغلاق النطاق */
            $$ = ast_new_node(NODE_OBJECT_DECL, @3.first_line);   /* عقدة الأوبجكت */
            $$->name = strdup($3);                          /* اسمه */
            if ($6) ast_add_child($$, $6);                  /* جسمه */
        }                                                 /* نهاية الكود */
    ;                                                     /* نهاية قاعدة تعريف object */

primaryCtorOpt                                          /* الباني الأساسي اختياري */
    : /* فاضي */                    { $$ = NULL; }      /* بدون باني */
    | '(' classParamListOpt ')'     { $$ = $2; }        /* بين قوسين */
    ;                                                     /* نهاية قاعدة تعريف object */

classParamListOpt                                         /* قاعدة: معاملات الباني (اختيارية) */
    : /* فاضي */                    { $$ = NULL; }      /* قوسين فاضيين */
    | classParamList                { $$ = $1; }        /* قائمة معاملات */
    ;                                                     /* نهاية قاعدة معاملات الباني (اختيارية) */

classParamList                                            /* قاعدة: قائمة معاملات الباني */
    : classParam                    { $$ = $1; }        /* معامل واحد */
    | classParamList ',' classParam { $$ = append_symbol($1, $3); }   /* معامل إضافي */
    ;                                                     /* نهاية قاعدة قائمة معاملات الباني */

classParam                                                /* قاعدة: معامل باني واحد */
    : modifiers valVarOpt IDENTIFIER ':' type defaultOpt    /* val/var اسم : نوع */
        {                                                 /* بداية كود القاعدة */
            SymbolKind k = ($2 == 1) ? SYM_VAL : ($2 == 2) ? SYM_VAR : SYM_PARAM;   /* نوع الرمز */
            set_decl_line(@3.first_line);                   /* سطره */
            $$ = create_symbol($3, $5, k, $1);              /* إنشاء الرمز */
        }                                                 /* نهاية الكود */
    ;                                                     /* نهاية قاعدة معامل باني واحد */

valVarOpt                                                 /* قاعدة: val أو var أو لا شي */
    : /* فاضي */    { $$ = 0; }                         /* معامل عادي */
    | KEYWORD_VAL   { $$ = 1; }                         /* val */
    | KEYWORD_VAR   { $$ = 2; }                         /* var */
    ;                                                     /* نهاية قاعدة val أو var أو لا شي */

defaultOpt                                              /* قيمة افتراضية */
    : /* فاضي */    { $$ = NULL; }                      /* ما فيش */
    | '=' expr      { $$ = $2; }                        /* = تعبير */
    ;                                                     /* نهاية قاعدة val أو var أو لا شي */

superTypesOpt                                           /* الوراثة اختيارية */
    : /* فاضي */
    | ':' superTypeList                                 /* : قائمة الآباء */
    ;                                                     /* نهاية قاعدة val أو var أو لا شي */

superTypeList                                             /* قاعدة: قائمة الآباء */
    : superType                                         /* أب واحد */
    | superTypeList ',' superType                       /* أكثر من واحد */
    ;                                                     /* نهاية قاعدة قائمة الآباء */

superType                                                 /* قاعدة: أب واحد */
    : type                                              /* واجهة */
    | type '(' argListOpt ')'                           /* كلاس أب مع معاملاته */
    ;                                                     /* نهاية قاعدة أب واحد */

classBodyOpt                                            /* جسم الكلاس اختياري */
    : /* فاضي */             { $$ = NULL; }             /* بدون جسم */
    | '{' memberList '}'   { $$ = $2; }                 /* بين قوسين */
    ;                                                     /* نهاية قاعدة أب واحد */

memberList                                              /* أعضاء الكلاس */
    : /* فاضي */
        { $$ = ast_new_node(NODE_DECL_LIST, 0); }       /* قائمة فاضية */
    | memberList declaration ';'                          /* صيغة: memberList declaration ';' */
        {                                                 /* بداية كود القاعدة */
            $$ = $1;                                    /* نفس القائمة */
            if ($2) ast_add_child($$, $2);              /* إضافة العضو */
        }                                                 /* نهاية الكود */
    | memberList ';'     { $$ = $1; }                     /* تمرير النتيجة */
    ;                                                     /* نهاية قاعدة أب واحد */

/* ================= 4) الدوال والمتغيرات ================= */
funDecl                                                   /* قاعدة: تعريف دالة */
    : modifiers KEYWORD_FUN IDENTIFIER '(' paramListOpt ')' retTypeOpt   /* fun اسم(معاملات): نوع */
        {                                                 /* بداية كود القاعدة */
            set_decl_line(@3.first_line);               /* سطر الدالة */
            $<sym>$ = declare_function($3, $5, $7, $1); /* تسجيلها وحفظ رمزها */
            enter_scope(SCOPE_FUNCTION, $3);            /* نطاق الدالة */
            add_parameters_to_scope($5);                /* إضافة المعاملات */
        }                                                 /* نهاية الكود */
      funBody                                           /* جسم الدالة */
        {                                                 /* بداية كود القاعدة */
            Symbol *f = $<sym>8;                        /* رمز الدالة المحفوظ */
            if (f && !f->type && $9 && $9->type == NODE_BLOCK)   /* بلوك بدون نوع مكتوب */
                f->type = create_base_type("Unit", NULL);        /* نوعها Unit */
            leave_scope();                              /* إغلاق النطاق */

            $$ = ast_new_node(NODE_FUN_DECL, @3.first_line);   /* عقدة الدالة */
            $$->name = strdup($3);                      /* اسمها */
            $$->type_name = type_str($7);               /* نوع الإرجاع */
            ast_add_child($$, params_to_ast($5, @3.first_line));   /* المعاملات */
            if ($9) ast_add_child($$, $9);        /* جسم الدالة */
        }                                                 /* نهاية الكود */
    ;                                                     /* نهاية قاعدة تعريف دالة */

funBody                                                   /* قاعدة: جسم الدالة */
    : /* فاضي */    { $$ = NULL; }                      /* دالة بدون جسم */
    | block         { $$ = $1; }                        /* جسم بين قوسين */
    | '=' expr      {                                     /* صيغة: '=' expr */
                        /* fun f() = e  نفس  fun f() { return e } */
                        $$ = ast_new_node(NODE_RETURN_STMT, @1.first_line);   /* عقدة return */
                        if ($2) ast_add_child($$, $2);  /* التعبير */
                    }                                     /* نهاية الكود */
    ;                                                     /* نهاية قاعدة جسم الدالة */

retTypeOpt                                              /* نوع الإرجاع */
    : /* فاضي */    { $$ = NULL; }                      /* مش مكتوب */
    | ':' type      { $$ = $2; }                        /* : نوع */
    ;                                                     /* نهاية قاعدة جسم الدالة */

paramListOpt                                              /* قاعدة: معاملات الدالة (اختيارية) */
    : /* فاضي */    { $$ = NULL; }                      /* بدون معاملات */
    | paramList     { $$ = $1; }                        /* فيه معاملات */
    ;                                                     /* نهاية قاعدة معاملات الدالة (اختيارية) */

paramList                                                 /* قاعدة: قائمة المعاملات */
    : param                 { $$ = $1; }                /* معامل واحد */
    | paramList ',' param   { $$ = append_symbol($1, $3); }   /* معامل إضافي */
    ;                                                     /* نهاية قاعدة قائمة المعاملات */

param                                                     /* قاعدة: معامل واحد */
    : modifiers IDENTIFIER ':' type defaultOpt          /* اسم : نوع */
        {                                                 /* بداية كود القاعدة */
            set_decl_line(@2.first_line);               /* سطره */
            $$ = create_symbol($2, $4, SYM_PARAM, $1 | ($5 ? SEM_PARAM_DEFAULT : 0));   /* رمز المعامل */
        }                                                 /* نهاية الكود */
    ;                                                     /* نهاية قاعدة معامل واحد */

propertyDecl                                              /* قاعدة: تعريف متغير */
    : modifiers KEYWORD_VAL IDENTIFIER typeAnnOpt initOpt   /* val */
        {                                                 /* بداية كود القاعدة */
            set_decl_line(@3.first_line);               /* سطره */
            insert_symbol($3, $4, SYM_VAL, $1);         /* تسجيله */
            $$ = ast_new_node(NODE_VAR_DECL, @3.first_line);   /* عقدة المتغير */
            $$->name = strdup($3);                      /* اسمه */
            $$->is_mutable = 0;                         /* ثابت */
            $$->type_name = type_str($4);               /* نوعه */
            if ($5) ast_add_child($$, $5);              /* قيمته */
        }                                                 /* نهاية الكود */
    | modifiers KEYWORD_VAR IDENTIFIER typeAnnOpt initOpt   /* var */
        {                                                 /* بداية كود القاعدة */
            set_decl_line(@3.first_line);               /* سطره */
            insert_symbol($3, $4, SYM_VAR, $1);         /* تسجيله */
            $$ = ast_new_node(NODE_VAR_DECL, @3.first_line);   /* عقدة المتغير */
            $$->name = strdup($3);                      /* اسمه */
            $$->is_mutable = 1;                         /* قابل للتغيير */
            $$->type_name = type_str($4);               /* نوعه */
            if ($5) ast_add_child($$, $5);              /* قيمته */
        }                                                 /* نهاية الكود */
    ;                                                     /* نهاية قاعدة تعريف متغير */

typeAnnOpt                                              /* نوع المتغير اختياري */
    : /* فاضي */    { $$ = NULL; }                      /* مش مكتوب */
    | ':' type      { $$ = $2; }                        /* : نوع */
    ;                                                     /* نهاية قاعدة تعريف متغير */

initOpt                                                 /* القيمة الأولية */
    : /* فاضي */    { $$ = NULL; }                      /* ما فيش */
    | '=' expr      { $$ = $2; }                        /* = تعبير */
    ;                                                     /* نهاية قاعدة تعريف متغير */

/* ================= 5) الأنواع ================= */
type                                                      /* قاعدة: نوع البيانات */
    : simpleType %prec LOWER_THAN_TYPE_SUFFIX { $$ = $1; }                            /* نوع عادي */
    | simpleType '?'                        { $$ = create_nullable_type($1); }      /* نوع يقبل null */
    | '(' typeListOpt ')' OP_ARROW type     { $$ = create_function_type($2, $5); }  /* نوع دالة */
    ;                                                     /* نهاية قاعدة نوع البيانات */

simpleType                                                /* قاعدة: نوع بسيط */
    : IDENTIFIER typeArgsOpt                { $$ = create_base_type($1, $2); }      /* Int أو List<Int> */
    | simpleType '.' IDENTIFIER typeArgsOpt { $$ = qualify_type($1, $3, $4); }      /* a.B */
    ;                                                     /* نهاية قاعدة نوع بسيط */

typeArgsOpt                                               /* قاعدة: معاملات النوع العام */
    : /* فاضي */ %prec LOWER_THAN_TYPE_SUFFIX { $$ = NULL; }
    | '<' typeList '>'      { $$ = $2; }                /* <أنواع> */
    ;                                                     /* نهاية قاعدة معاملات النوع العام */

typeListOpt                                               /* قاعدة: قائمة أنواع اختيارية */
    : /* فاضي */            { $$ = NULL; }              /* قائمة فاضية */
    | typeList              { $$ = $1; }                /* فيها أنواع */
    ;                                                     /* نهاية قاعدة قائمة أنواع اختيارية */

typeList                                                  /* قاعدة: قائمة أنواع */
    : type                  { $$ = typelist_append(NULL, $1); }   /* أول نوع */
    | typeList ',' type     { $$ = typelist_append($1, $3); }     /* نوع إضافي */
    ;                                                     /* نهاية قاعدة قائمة أنواع */

/* ================= 6) الجمل ================= */
block                                                     /* قاعدة: بلوك بين {} */
    : '{' { enter_scope(SCOPE_BLOCK, "block"); } statements '}'   /* { نطاق جديد وجمل } */
        {                                                 /* بداية كود القاعدة */
            leave_scope();                                /* إغلاق النطاق */
            $$ = ast_new_node(NODE_BLOCK, @1.first_line); /* عقدة البلوك */
            if ($3) ast_add_child($$, $3);                /* الجمل */
        }                                                 /* نهاية الكود */
    ;                                                     /* نهاية قاعدة بلوك بين {} */

statements                                                /* قاعدة: قائمة الجمل */
    : /* فاضي */
        { $$ = ast_new_node(NODE_STMT_LIST, 0); }         /* قائمة جمل جديدة */
    | statements statement ';'                            /* صيغة: statements statement ';' */
        {                                                 /* بداية كود القاعدة */
            $$ = $1;                                      /* تمرير النتيجة */
            if ($2) ast_add_child($$, $2);                /* إضافة الابن للعقدة */
        }                                                 /* نهاية الكود */
    | statements ';'     { $$ = $1; }                     /* تمرير النتيجة */
    ;                                                     /* نهاية قاعدة قائمة الجمل */

statement                                                 /* قاعدة: جملة واحدة */
    : propertyDecl                              /* تعريف متغير */
        { $$ = $1; }                                      /* تمرير النتيجة */
    | funDecl                                   /* دالة محلية */
        { $$ = $1; }                                      /* تمرير النتيجة */
    | iterationStatement                                /* حلقة */
        { $$ = $1; }                                      /* تمرير النتيجة */
    | KEYWORD_RETURN exprOpt                    /* return */
        {                                                 /* بداية كود القاعدة */
            $$ = ast_new_node(NODE_RETURN_STMT, @1.first_line);   /* عقدتها */
            if ($2) ast_add_child($$, $2);              /* القيمة */
        }                                                 /* نهاية الكود */
    | KEYWORD_BREAK                             /* break */
        { $$ = ast_new_node(NODE_BREAK_STMT, @1.first_line); }  /* بناء عقدة العملية */
    | KEYWORD_CONTINUE                          /* continue */
        { $$ = ast_new_node(NODE_CONTINUE_STMT, @1.first_line); }  /* بناء عقدة العملية */
    | KEYWORD_THROW expr                        /* throw */
        {                                                 /* بداية كود القاعدة */
            $$ = ast_new_node(NODE_THROW_STMT, @1.first_line);    /* عقدتها */
            if ($2) ast_add_child($$, $2);              /* الاستثناء */
        }                                                 /* نهاية الكود */
    | expr                                      /* تعبير كجملة */
        {                                                 /* بداية كود القاعدة */
            $$ = ast_new_node(NODE_EXPR_STMT, @1.first_line);     /* عقدتها */
            if ($1) ast_add_child($$, $1);              /* التعبير */
        }                                                 /* نهاية الكود */
    ;                                                     /* نهاية قاعدة جملة واحدة */

exprOpt                                                   /* قاعدة: تعبير اختياري */
    : /* فاضي */  { $$ = NULL; }                        /* بدون تعبير */
    | expr        { $$ = $1; }                          /* فيه تعبير */
    ;                                                     /* نهاية قاعدة تعبير اختياري */

iterationStatement                                        /* قاعدة: الحلقات */
    : KEYWORD_WHILE '(' expr ')' controlBody            /* while */
        {                                                 /* بداية كود القاعدة */
            $$ = ast_new_node(NODE_WHILE_STMT, @1.first_line);    /* عقدتها */
            if ($3) ast_add_child($$, $3);              /* الشرط */
            if ($5) ast_add_child($$, $5);              /* الجسم */
        }                                                 /* نهاية الكود */
    | KEYWORD_DO controlBody semiOpt KEYWORD_WHILE '(' expr ')'  /* صيغة: KEYWORD_DO controlBody semiOpt KEYWORD_WHILE '(' expr ')' */
        {                                                 /* بداية كود القاعدة */
            $$ = ast_new_node(NODE_DO_WHILE_STMT, @1.first_line); /* عقدتها */
            if ($2) ast_add_child($$, $2);              /* الجسم */
            if ($6) ast_add_child($$, $6);              /* الشرط */
        }                                                 /* نهاية الكود */
    | KEYWORD_FOR '(' IDENTIFIER KEYWORD_IN expr ')'    /* for (x in ...) */
        {                                                 /* بداية كود القاعدة */
            enter_scope(SCOPE_BLOCK, "for");            /* نطاق الحلقة */
            set_decl_line(@3.first_line);               /* سطر المتغير */
            insert_symbol($3, NULL, SYM_VAL, 0);        /* متغير الحلقة */
        }                                                 /* نهاية الكود */
      controlBody                                       /* جسم الحلقة */
        {                                                 /* بداية كود القاعدة */
            leave_scope();                              /* إغلاق النطاق */
            $$ = ast_new_node(NODE_FOR_STMT, @1.first_line);      /* عقدتها */
            $$->name = strdup($3);                      /* اسم المتغير */
            if ($5) ast_add_child($$, $5);              /* المجموعة أو المدى */
            if ($8) ast_add_child($$, $8);              /* الجسم */
        }                                                 /* نهاية الكود */
    ;                                                     /* نهاية قاعدة الحلقات */

semiOpt                                                   /* قاعدة: فاصلة منقوطة اختيارية */
    : /* فاضي */
    | ';'                                                 /* أو فاصلة منقوطة */
    ;                                                     /* نهاية قاعدة فاصلة منقوطة اختيارية */

controlBody                                             /* جسم شرط أو حلقة */
    : block     { $$ = $1; }                            /* بلوك */
    | statement { $$ = $1; }                            /* جملة وحدة */
    ;                                                     /* نهاية قاعدة فاصلة منقوطة اختيارية */

/* ================= 7) التعبيرات ================= */
expr                                                      /* قاعدة: التعبير العام */
    : assignmentExpr { $$ = $1; }                         /* تمرير النتيجة */
    | ifExpr         { $$ = $1; }                         /* تمرير النتيجة */
    ;                                                     /* نهاية قاعدة التعبير العام */

assignmentExpr                                            /* قاعدة: الإسناد */
    : logicalOrExpr                                     /* بدون إسناد */
        { $$ = $1; }                                      /* تمرير النتيجة */
    | postfixExpr '=' expr                    /* = */
        {                                                 /* بداية كود القاعدة */
            $$ = ast_new_node(NODE_ASSIGN_STMT, @2.first_line);   /* عقدة إسناد */
            $$->name = strdup("=");                     /* رمز العملية */
            ast_add_child($$, $1);                      /* الأيسر */
            ast_add_child($$, $3);                      /* الأيمن */
        }                                                 /* نهاية الكود */
    | postfixExpr OP_ADD_ASSIGN expr          /* += */
        {                                                 /* بداية كود القاعدة */
            $$ = ast_new_node(NODE_ASSIGN_STMT, @2.first_line);   /* عقدة إسناد */
            $$->name = strdup("+=");                    /* رمز العملية */
            ast_add_child($$, $1);                      /* الأيسر */
            ast_add_child($$, $3);                      /* الأيمن */
        }                                                 /* نهاية الكود */
    | postfixExpr OP_SUB_ASSIGN expr          /* -= */
        {                                                 /* بداية كود القاعدة */
            $$ = ast_new_node(NODE_ASSIGN_STMT, @2.first_line);   /* عقدة إسناد */
            $$->name = strdup("-=");                    /* رمز العملية */
            ast_add_child($$, $1);                      /* الأيسر */
            ast_add_child($$, $3);                      /* الأيمن */
        }                                                 /* نهاية الكود */
    | postfixExpr OP_MUL_ASSIGN expr          /* *= */
        {                                                 /* بداية كود القاعدة */
            $$ = ast_new_node(NODE_ASSIGN_STMT, @2.first_line);   /* عقدة إسناد */
            $$->name = strdup("*=");                    /* رمز العملية */
            ast_add_child($$, $1);                      /* الأيسر */
            ast_add_child($$, $3);                      /* الأيمن */
        }                                                 /* نهاية الكود */
    | postfixExpr OP_DIV_ASSIGN expr          /* قسمة وإسناد */
        {                                                 /* بداية كود القاعدة */
            $$ = ast_new_node(NODE_ASSIGN_STMT, @2.first_line);   /* عقدة إسناد */
            $$->name = strdup("/=");                    /* رمز العملية */
            ast_add_child($$, $1);                      /* الأيسر */
            ast_add_child($$, $3);                      /* الأيمن */
        }                                                 /* نهاية الكود */
    | postfixExpr OP_MOD_ASSIGN expr          /* %= */
        {                                                 /* بداية كود القاعدة */
            $$ = ast_new_node(NODE_ASSIGN_STMT, @2.first_line);   /* عقدة إسناد */
            $$->name = strdup("%=");                    /* رمز العملية */
            ast_add_child($$, $1);                      /* الأيسر */
            ast_add_child($$, $3);                      /* الأيمن */
        }                                                 /* نهاية الكود */
    ;                                                     /* نهاية قاعدة الإسناد */

logicalOrExpr                                             /* قاعدة: عملية OR */
    : logicalAndExpr                                    /* المستوى التالي */
        { $$ = $1; }                                      /* تمرير النتيجة */
    | logicalOrExpr OP_OR logicalAndExpr                /* || */
        { $$ = ast_new_binary("||", $1, $3, @2.first_line); }  /* بناء عقدة العملية */
    ;                                                     /* نهاية قاعدة عملية OR */

logicalAndExpr                                            /* قاعدة: عملية AND */
    : equalityExpr                                      /* المستوى التالي */
        { $$ = $1; }                                      /* تمرير النتيجة */
    | logicalAndExpr OP_AND equalityExpr                /* && */
        { $$ = ast_new_binary("&&", $1, $3, @2.first_line); }  /* بناء عقدة العملية */
    ;                                                     /* نهاية قاعدة عملية AND */

equalityExpr                                              /* قاعدة: المساواة */
    : relationalExpr                                    /* المستوى التالي */
        { $$ = $1; }                                      /* تمرير النتيجة */
    | equalityExpr OP_EQ relationalExpr                 /* == */
        { $$ = ast_new_binary("==", $1, $3, @2.first_line); }  /* بناء عقدة العملية */
    | equalityExpr OP_NOT_EQ relationalExpr             /* != */
        { $$ = ast_new_binary("!=", $1, $3, @2.first_line); }  /* بناء عقدة العملية */
    ;                                                     /* نهاية قاعدة المساواة */

relationalExpr                                            /* قاعدة: المقارنة */
    : namedCheckExpr                                    /* المستوى التالي */
        { $$ = $1; }                                      /* تمرير النتيجة */
    | relationalExpr '<' namedCheckExpr                 /* أصغر */
        { $$ = ast_new_binary("<", $1, $3, @2.first_line); }  /* بناء عقدة العملية */
    | relationalExpr '>' namedCheckExpr                 /* أكبر */
        { $$ = ast_new_binary(">", $1, $3, @2.first_line); }  /* بناء عقدة العملية */
    | relationalExpr OP_LE namedCheckExpr               /* أصغر أو يساوي */
        { $$ = ast_new_binary("<=", $1, $3, @2.first_line); }  /* بناء عقدة العملية */
    | relationalExpr OP_GE namedCheckExpr               /* أكبر أو يساوي */
        { $$ = ast_new_binary(">=", $1, $3, @2.first_line); }  /* بناء عقدة العملية */
    ;                                                     /* نهاية قاعدة المقارنة */

namedCheckExpr                                            /* قاعدة: فحص in و is */
    : elvisExpr                                         /* المستوى التالي */
        { $$ = $1; }                                      /* تمرير النتيجة */
    | namedCheckExpr KEYWORD_IN elvisExpr               /* in */
        { $$ = ast_new_binary("in", $1, $3, @2.first_line); }  /* بناء عقدة العملية */
    | namedCheckExpr KEYWORD_IS type                    /* is */
        {                                                 /* بداية كود القاعدة */
            $$ = ast_new_node(NODE_BINARY_EXPR, @2.first_line);   /* عقدة ثنائية */
            $$->name = strdup("is");                    /* العملية */
            ast_add_child($$, $1);                      /* القيمة */
            { char *ts_ = type_str($3); if (ts_) { ast_add_child($$, ast_new_ident(ts_, @3.first_line)); free(ts_); } }   /* اسم النوع كابن */
        }                                                 /* نهاية الكود */
    | namedCheckExpr KEYWORD_NOT_IS type                /* !is */
        {                                                 /* بداية كود القاعدة */
            $$ = ast_new_node(NODE_BINARY_EXPR, @2.first_line);   /* عقدة ثنائية */
            $$->name = strdup("!is");                   /* العملية */
            ast_add_child($$, $1);                      /* القيمة */
            { char *ts_ = type_str($3); if (ts_) { ast_add_child($$, ast_new_ident(ts_, @3.first_line)); free(ts_); } }   /* اسم النوع كابن */
        }                                                 /* نهاية الكود */
    ;                                                     /* نهاية قاعدة فحص in و is */

elvisExpr                                                 /* قاعدة: عملية elvis */
    : rangeExpr                                         /* المستوى التالي */
        { $$ = $1; }                                      /* تمرير النتيجة */
    | elvisExpr OP_ELVIS rangeExpr                      /* ?: */
        { $$ = ast_new_binary("?:", $1, $3, @2.first_line); }  /* بناء عقدة العملية */
    ;                                                     /* نهاية قاعدة عملية elvis */

rangeExpr                                                 /* قاعدة: المدى */
    : additiveExpr                                      /* المستوى التالي */
        { $$ = $1; }                                      /* تمرير النتيجة */
    | rangeExpr OP_RANGE additiveExpr                   /* .. */
        { $$ = ast_new_binary("..", $1, $3, @2.first_line); }  /* بناء عقدة العملية */
    ;                                                     /* نهاية قاعدة المدى */

additiveExpr                                              /* قاعدة: الجمع والطرح */
    : multiplicativeExpr                                /* المستوى التالي */
        { $$ = $1; }                                      /* تمرير النتيجة */
    | additiveExpr '+' multiplicativeExpr               /* جمع */
        { $$ = ast_new_binary("+", $1, $3, @2.first_line); }  /* بناء عقدة العملية */
    | additiveExpr '-' multiplicativeExpr               /* طرح */
        { $$ = ast_new_binary("-", $1, $3, @2.first_line); }  /* بناء عقدة العملية */
    ;                                                     /* نهاية قاعدة الجمع والطرح */

multiplicativeExpr                                        /* قاعدة: الضرب والقسمة */
    : asExpr                                            /* المستوى التالي */
        { $$ = $1; }                                      /* تمرير النتيجة */
    | multiplicativeExpr '*' asExpr                     /* ضرب */
        { $$ = ast_new_binary("*", $1, $3, @2.first_line); }  /* بناء عقدة العملية */
    | multiplicativeExpr '/' asExpr                     /* قسمة */
        { $$ = ast_new_binary("/", $1, $3, @2.first_line); }  /* بناء عقدة العملية */
    | multiplicativeExpr '%' asExpr                     /* باقي */
        { $$ = ast_new_binary("%", $1, $3, @2.first_line); }  /* بناء عقدة العملية */
    ;                                                     /* نهاية قاعدة الضرب والقسمة */

asExpr                                                    /* قاعدة: تحويل النوع */
    : unaryExpr                                         /* المستوى التالي */
        { $$ = $1; }                                      /* تمرير النتيجة */
    | asExpr KEYWORD_AS type                            /* as */
        {                                                 /* بداية كود القاعدة */
            $$ = ast_new_node(NODE_BINARY_EXPR, @2.first_line);   /* عقدة ثنائية */
            $$->name = strdup("as");                    /* العملية */
            ast_add_child($$, $1);                      /* القيمة */
            { char *ts_ = type_str($3); if (ts_) { ast_add_child($$, ast_new_ident(ts_, @3.first_line)); free(ts_); } }   /* النوع الهدف */
        }                                                 /* نهاية الكود */
    | asExpr OP_AS_SAFE type                            /* as? */
        {                                                 /* بداية كود القاعدة */
            $$ = ast_new_node(NODE_BINARY_EXPR, @2.first_line);   /* عقدة ثنائية */
            $$->name = strdup("as?");                   /* العملية */
            ast_add_child($$, $1);                      /* القيمة */
            { char *ts_ = type_str($3); if (ts_) { ast_add_child($$, ast_new_ident(ts_, @3.first_line)); free(ts_); } }   /* النوع الهدف */
        }                                                 /* نهاية الكود */
    ;                                                     /* نهاية قاعدة تحويل النوع */

unaryExpr                                                 /* قاعدة: العمليات الأحادية */
    : postfixExpr                                       /* المستوى التالي */
        { $$ = $1; }                                      /* تمرير النتيجة */
    | '-' unaryExpr %prec UMINUS                        /* سالب */
        { $$ = ast_new_unary("-", $2, @1.first_line); }   /* بناء عقدة العملية */
    | '+' unaryExpr %prec UMINUS                        /* موجب */
        { $$ = ast_new_unary("+", $2, @1.first_line); }   /* بناء عقدة العملية */
    | '!' unaryExpr                                     /* نفي */
        { $$ = ast_new_unary("!", $2, @1.first_line); }   /* بناء عقدة العملية */
    | OP_INCR unaryExpr %prec PREFIX                    /* ++x */
        { $$ = ast_new_unary("++(pre)", $2, @1.first_line); }  /* بناء عقدة العملية */
    | OP_DECR unaryExpr %prec PREFIX                    /* --x */
        { $$ = ast_new_unary("--(pre)", $2, @1.first_line); }  /* بناء عقدة العملية */
    ;                                                     /* نهاية قاعدة العمليات الأحادية */

postfixExpr                                               /* قاعدة: العمليات اللاحقة */
    : primary                                           /* تعبير أساسي */
        { $$ = $1; }                                      /* تمرير النتيجة */
    | postfixExpr '.' IDENTIFIER                        /* obj.name */
        {                                                 /* بداية كود القاعدة */
            $$ = ast_new_node(NODE_MEMBER_EXPR, @2.first_line);   /* عقدة عضو */
            $$->name = strdup($3);                      /* اسم العضو */
            ast_add_child($$, $1);                      /* الكائن */
        }                                                 /* نهاية الكود */
    | postfixExpr OP_SAFE_NAV IDENTIFIER                /* obj?.name */
        {                                                 /* بداية كود القاعدة */
            $$ = ast_new_node(NODE_MEMBER_EXPR, @2.first_line);   /* عقدة عضو */
            $$->name = strdup($3);                      /* اسم العضو */
            $$->type_name = strdup("?.");               /* علامة الوصول الآمن */
            ast_add_child($$, $1);                      /* الكائن */
        }                                                 /* نهاية الكود */
    | postfixExpr '(' argListOpt ')'                    /* استدعاء دالة */
        {                                                 /* بداية كود القاعدة */
            $$ = ast_new_node(NODE_CALL_EXPR, @2.first_line);     /* عقدة استدعاء */
            ast_add_child($$, $1);                      /* المستدعى */
            if ($3) ast_add_child($$, $3);              /* المعاملات */
        }                                                 /* نهاية الكود */
    | postfixExpr '[' expr ']'                          /* arr[i] */
        {                                                 /* بداية كود القاعدة */
            $$ = ast_new_node(NODE_INDEX_EXPR, @2.first_line);    /* عقدة فهرسة */
            ast_add_child($$, $1);                      /* المصفوفة */
            if ($3) ast_add_child($$, $3);              /* الفهرس */
        }                                                 /* نهاية الكود */
    | postfixExpr OP_INCR %prec POSTFIX                 /* x++ */
        { $$ = ast_new_unary("++(post)", $1, @2.first_line); }  /* بناء عقدة العملية */
    | postfixExpr OP_DECR %prec POSTFIX                 /* x-- */
        { $$ = ast_new_unary("--(post)", $1, @2.first_line); }  /* بناء عقدة العملية */
    ;                                                     /* نهاية قاعدة العمليات اللاحقة */

primary                                                   /* قاعدة: التعبيرات الأساسية */
    : IDENTIFIER                                        /* اسم */
        {                                                 /* بداية كود القاعدة */
            if (!lookup_symbol($1)) record_reference($1);    /* لو مش معرف نتحققوا منه بعدين */
            $$ = ast_new_ident($1, @1.first_line);      /* عقدة معرف */
        }                                                 /* نهاية الكود */
    | INT_CONST                                         /* عدد صحيح */
        {                                                 /* بداية كود القاعدة */
            $$ = ast_new_int(strtoll($1, NULL, 10), @1.first_line);   /* تحويل النص لرقم */
            if (strpbrk($1, "lL")) $$->type_name = strdup("Long");    /* لاحقة L */
        }                                                 /* نهاية الكود */
    | FLOAT_CONST                                       /* عدد عشري */
        {                                                 /* بداية كود القاعدة */
            $$ = ast_new_float(strtod($1, NULL), @1.first_line);      /* تحويله */
            size_t fl_ = strlen($1);                    /* طول النص */
            if (fl_ && ($1[fl_ - 1] == 'f' || $1[fl_ - 1] == 'F')) $$->type_name = strdup("Float");   /* لاحقة f */
        }                                                 /* نهاية الكود */
    | CHAR_CONST                                        /* حرف */
        {                                                 /* بداية كود القاعدة */
            $$ = ast_new_string($1, @1.first_line);     /* نخزنوه كنص */
            $$->type_name = strdup("Char");          /* ونعلموه أنه Char */
        }                                                 /* نهاية الكود */
    | STRING_LITERAL                                    /* نص */
        { $$ = ast_new_string($1, @1.first_line); }       /* بناء عقدة العملية */
    | BOOL_CONST                                        /* true أو false */
        { $$ = ast_new_bool($1 && ($1[0] == 't' || $1[0] == 'T' || $1[0] == '1'), @1.first_line); }  /* بناء عقدة العملية */
    | NULL_CONST                                        /* null */
        { $$ = ast_new_null(@1.first_line); }             /* بناء عقدة العملية */
    | KEYWORD_THIS                                      /* this */
        { $$ = ast_new_ident("this", @1.first_line); }    /* بناء عقدة العملية */
    | '(' expr ')'                                      /* تعبير بين قوسين */
        { $$ = $2; }                                      /* تمرير النتيجة */
    | whenExpr                                          /* when */
        { $$ = $1; }                                      /* تمرير النتيجة */
    | tryExpr                                           /* try */
        { $$ = $1; }                                      /* تمرير النتيجة */
    ;                                                     /* نهاية قاعدة التعبيرات الأساسية */

argListOpt                                                /* قاعدة: وسائط اختيارية */
    : /* فاضي */  { $$ = NULL; }                        /* بدون معاملات */
    | argList     { $$ = $1; }                          /* فيه معاملات */
    ;                                                     /* نهاية قاعدة وسائط اختيارية */

argList                                                   /* قاعدة: قائمة الوسائط */
    : expr                                              /* أول معامل */
        {                                                 /* بداية كود القاعدة */
            $$ = ast_new_node(NODE_ARG_LIST, 0);        /* قائمة جديدة */
            if ($1) ast_add_child($$, $1);              /* إضافته */
        }                                                 /* نهاية الكود */
    | argList ',' expr                                  /* معامل إضافي */
        {                                                 /* بداية كود القاعدة */
            $$ = $1;                                    /* نفس القائمة */
            if ($3) ast_add_child($$, $3);              /* إضافته */
        }                                                 /* نهاية الكود */
    ;                                                     /* نهاية قاعدة قائمة الوسائط */

/* ---------- if ---------- */
ifExpr                                                    /* قاعدة: تعبير if */
    : KEYWORD_IF '(' expr ')' controlBody %prec LOWER_THAN_ELSE   /* if بدون else */
        {                                                 /* بداية كود القاعدة */
            $$ = ast_new_node(NODE_IF_STMT, @1.first_line);       /* عقدة if */
            $$->name = strdup("if");                    /* علامتها */
            if ($3) ast_add_child($$, $3);              /* الشرط */
            if ($5) ast_add_child($$, $5);              /* الجسم */
        }                                                 /* نهاية الكود */
    | KEYWORD_IF '(' expr ')' controlBody KEYWORD_ELSE controlBody   /* if مع else */
        {                                                 /* بداية كود القاعدة */
            $$ = ast_new_node(NODE_IF_STMT, @1.first_line);       /* عقدة if */
            $$->name = strdup("if");                    /* علامتها */
            if ($3) ast_add_child($$, $3);              /* الشرط */
            if ($5) ast_add_child($$, $5);              /* لو صح */
            if ($7) ast_add_child($$, $7);              /* لو خطأ */
        }                                                 /* نهاية الكود */
    ;                                                     /* نهاية قاعدة تعبير if */

/* ---------- when ---------- */
whenExpr                                                  /* قاعدة: تعبير when */
    : KEYWORD_WHEN whenSubjectOpt '{' whenEntries '}'   /* when (x) { فروع } */
        {                                                 /* بداية كود القاعدة */
            $$ = ast_new_node(NODE_IF_STMT, @1.first_line);       /* نمثلوها كعقدة if */
            $$->name = strdup("when");                  /* باسم when */
            if ($2) ast_add_child($$, $2);              /* الموضوع */
            if ($4) ast_add_child($$, $4);              /* الفروع */
        }                                                 /* نهاية الكود */
    ;                                                     /* نهاية قاعدة تعبير when */

whenSubjectOpt                                            /* قاعدة: موضوع when */
    : /* فاضي */ { $$ = NULL; }                         /* بدون موضوع */
    | '(' expr ')' { $$ = $2; }                         /* (تعبير) */
    ;                                                     /* نهاية قاعدة موضوع when */

whenEntries                                             /* فروع when */
    : /* فاضي */
        { $$ = ast_new_node(NODE_STMT_LIST, 0); }       /* قائمة فاضية */
    | whenEntries whenEntry                             /* فرع جديد */
        {                                                 /* بداية كود القاعدة */
            $$ = $1;                                    /* نفس القائمة */
            if ($2) ast_add_child($$, $2);              /* إضافة الفرع */
        }                                                 /* نهاية الكود */
    ;                                                     /* نهاية قاعدة موضوع when */

whenEntry                                                 /* قاعدة: فرع من when */
    : whenCondList OP_ARROW controlBody ';'             /* شروط -> جسم */
        {                                                 /* بداية كود القاعدة */
            $$ = ast_new_node(NODE_BLOCK, @2.first_line);    /* عقدة الفرع */
            if ($1) ast_add_child($$, $1);              /* الشروط */
            if ($3) ast_add_child($$, $3);              /* الجسم */
        }                                                 /* نهاية الكود */
    | KEYWORD_ELSE OP_ARROW controlBody ';'         /* else -> جسم */
        {                                                 /* بداية كود القاعدة */
            $$ = ast_new_node(NODE_BLOCK, @1.first_line);    /* عقدة الفرع */
            $$->name = strdup("else");                  /* علامة else */
            if ($3) ast_add_child($$, $3);              /* الجسم */
        }                                                 /* نهاية الكود */
    ;                                                     /* نهاية قاعدة فرع من when */

whenCondList                                              /* قاعدة: شروط الفرع */
    : whenCond                                          /* أول شرط */
        {                                                 /* بداية كود القاعدة */
            $$ = ast_new_node(NODE_ARG_LIST, 0);        /* قائمة شروط */
            if ($1) ast_add_child($$, $1);              /* إضافته */
        }                                                 /* نهاية الكود */
    | whenCondList ',' whenCond                         /* شرط إضافي */
        {                                                 /* بداية كود القاعدة */
            $$ = $1;                                    /* نفس القائمة */
            if ($3) ast_add_child($$, $3);              /* إضافته */
        }                                                 /* نهاية الكود */
    ;                                                     /* نهاية قاعدة شروط الفرع */

whenCond                                                  /* قاعدة: شرط واحد */
    : expr { $$ = $1; }                                 /* الشرط تعبير */
    ;                                                     /* نهاية قاعدة شرط واحد */

/* ---------- try / catch / finally ---------- */
tryExpr                                                   /* قاعدة: تعبير try */
    : KEYWORD_TRY block catchList                       /* try مع catch */
        {                                                 /* بداية كود القاعدة */
            $$ = ast_new_node(NODE_TRY_STMT, @1.first_line);    /* عقدة try */
            if ($2) ast_add_child($$, $2);              /* البلوك */
            if ($3) ast_add_child($$, $3);              /* قائمة catch */
        }                                                 /* نهاية الكود */
    | KEYWORD_TRY block finallyBlock                    /* try مع finally */
        {                                                 /* بداية كود القاعدة */
            $$ = ast_new_node(NODE_TRY_STMT, @1.first_line);    /* عقدة try */
            if ($2) ast_add_child($$, $2);              /* البلوك */
            if ($3) ast_add_child($$, $3);              /* finally */
        }                                                 /* نهاية الكود */
    | KEYWORD_TRY block catchList finallyBlock          /* الاثنين */
        {                                                 /* بداية كود القاعدة */
            $$ = ast_new_node(NODE_TRY_STMT, @1.first_line);    /* عقدة try */
            if ($2) ast_add_child($$, $2);              /* البلوك */
            if ($3) ast_add_child($$, $3);              /* قائمة catch */
            if ($4) ast_add_child($$, $4);              /* finally */
        }                                                 /* نهاية الكود */
    ;                                                     /* نهاية قاعدة تعبير try */

finallyBlock                                              /* قاعدة: بلوك finally */
    : KEYWORD_FINALLY block                             /* finally { } */
        {                                                 /* بداية كود القاعدة */
            $$ = ast_new_node(NODE_BLOCK, @1.first_line);    /* عقدة بلوك */
            $$->name = strdup("finally");               /* علامة finally */
            if ($2) ast_add_child($$, $2);              /* محتواه */
        }                                                 /* نهاية الكود */
    ;                                                     /* نهاية قاعدة بلوك finally */

catchList                                                 /* قاعدة: قائمة catch */
    : catchClause                                       /* أول catch */
        {                                                 /* بداية كود القاعدة */
            $$ = ast_new_node(NODE_STMT_LIST, 0);       /* قائمة */
            if ($1) ast_add_child($$, $1);              /* إضافته */
        }                                                 /* نهاية الكود */
    | catchList catchClause                             /* catch إضافي */
        {                                                 /* بداية كود القاعدة */
            $$ = $1;                                    /* نفس القائمة */
            if ($2) ast_add_child($$, $2);              /* إضافته */
        }                                                 /* نهاية الكود */
    ;                                                     /* نهاية قاعدة قائمة catch */

catchClause                                               /* قاعدة: catch واحد */
    : KEYWORD_CATCH '(' IDENTIFIER ':' type ')'         /* catch (e: Type) */
        {                                                 /* بداية كود القاعدة */
            enter_scope(SCOPE_BLOCK, "catch");          /* نطاق catch */
            set_decl_line(@3.first_line);               /* سطره */
            insert_symbol($3, $5, SYM_PARAM, 0);        /* متغير الاستثناء */
        }                                                 /* نهاية الكود */
      block                                             /* الجسم */
        {                                                 /* بداية كود القاعدة */
            leave_scope();                              /* إغلاق النطاق */
            $$ = ast_new_node(NODE_CATCH_CLAUSE, @3.first_line);   /* عقدة catch */
            $$->name = strdup($3);                      /* اسم المتغير */
            $$->type_name = type_str($5);               /* نوع الاستثناء */
            if ($8) ast_add_child($$, $8);              /* الجسم */
        }                                                 /* نهاية الكود */
    ;                                                     /* نهاية قاعدة catch واحد */

%%   /* بعدها كود C إضافي */

void yyerror(const char *s) {   /* تتنادى لما يصير خطأ نحوي */
    fprintf(stderr, "Parse error on line %d near '%s': %s\n", line_count, yytext, s);   /* رقم السطر والتوكن والسبب */
}                                                         /* نهاية الكود */
