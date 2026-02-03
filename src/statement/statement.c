#include <statement/statement.h>

#include <stdlib.h>

#include <ast/ast.h>
#include <scanner/scanner.h>
#include <scanner/token.h>
#include <global/global.h>

void match(int t, char *what) {
  if (Token.token == t) {
    scan(&Token);
  } else {
    printf("%s expected on line %d\n", what, Line);
    exit(1);
  }
}

void semi(void) {
  match(T_SEMI, ";");
}

void statements(void) {
  struct ast_node *tree;
  int reg;

  while (1) {
    match(T_PRINT, "print");

    tree = binexpr(0);
    reg = genAST(tree);
    genprintint(reg);
    genfreeregs();

    semi();
    if (Token.token == T_EOF)
      return;
  }
}