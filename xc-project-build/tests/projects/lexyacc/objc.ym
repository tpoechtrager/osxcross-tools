%{
int yylex(void);
void yyerror(const char *s);
%}
%token A
%%
s: | A;
%%
int yylex(void) { return 0; }
void yyerror(const char *s) { (void)s; }
