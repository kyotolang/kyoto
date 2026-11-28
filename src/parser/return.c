#include <internal/parser/statement.h>
#include <internal/global/global.h>
#include <internal/parser/match.h>
#include <internal/parser/parser.h>
#include <internal/scanner/scanner.h>
#include <internal/util/util.h>

ast_node *return_statement(void)
{
    ast_node *value = NULL;
    if (Functionid < 0)
        fatalf("return outside function on line %d\n", Line);
    match(T_RETURN, "return");
    if (Token.token != T_SEMI)
        value = binexpr(0);
    if (value == NULL && Gsym[Functionid].type != TYPE_VOID)
        fatalf("return expects %s, got void on line %d\n", type_name(Gsym[Functionid].type), Line);
    if (value && !type_compatible(Gsym[Functionid].type, value->type))
    {
        diagnostic_at(value->span);
        fatalf("return expects %s, got %s on line %d\n",
               type_name(Gsym[Functionid].type), type_name(value->type), Line);
    }
    if (value)
        value = coerce_interface(value, Gsym[Functionid].type);
    match_semi();
    return make_typed_node(A_RETURN, value, NULL, NULL, Gsym[Functionid].endlabel, Gsym[Functionid].type);
}
