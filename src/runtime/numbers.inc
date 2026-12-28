union number64 { uint64_t bits; double value; };
union number32 { uint32_t bits; float value; };

KYOTO_ABI uint64_t kyoto_numeric_cast(uint64_t bits, int from, int to)
{
    double value;
    if (from == TYPE_F32)
        value = (union number32){.bits = (uint32_t)bits}.value;
    else if (from == TYPE_F64)
        value = (union number64){.bits = bits}.value;
    else if (from == TYPE_U64)
    {
        if (to == TYPE_F32)
            return (union number32){.value = (float)bits}.bits;
        value = (double)bits;
    }
    else
    {
        if (to == TYPE_F32)
            return (union number32){.value = (float)(int64_t)bits}.bits;
        value = (double)(int64_t)bits;
    }
    if (to == TYPE_F32)
        return (union number32){.value = (float)value}.bits;
    return (union number64){.value = value}.bits;
}

#define NUMERIC_COMPARISONS(left, right) \
    case A_EQ: return (left) == (right); \
    case A_NE: return (left) != (right); \
    case A_LT: return (left) < (right); \
    case A_LE: return (left) <= (right); \
    case A_GT: return (left) > (right); \
    case A_GE: return (left) >= (right)

#define FLOAT_OPERATIONS(left, right, repr) \
    case A_ADD: return (union repr){.value = (left) + (right)}.bits; \
    case A_SUBTRACT: return (union repr){.value = (left) - (right)}.bits; \
    case A_MULTIPLY: return (union repr){.value = (left) * (right)}.bits; \
    case A_DIVIDE: return (union repr){.value = (left) / (right)}.bits

KYOTO_ABI uint64_t kyoto_numeric_binary(uint64_t left, uint64_t right, int op, int type)
{
    if (type == TYPE_F32)
    {
        float a = (union number32){.bits = (uint32_t)left}.value;
        float b = (union number32){.bits = (uint32_t)right}.value;
        switch (op) { NUMERIC_COMPARISONS(a, b); FLOAT_OPERATIONS(a, b, number32); }
    }
    else if (type == TYPE_F64)
    {
        double a = (union number64){.bits = left}.value;
        double b = (union number64){.bits = right}.value;
        switch (op) { NUMERIC_COMPARISONS(a, b); FLOAT_OPERATIONS(a, b, number64); }
    }
    else
    {
        switch (op)
        {
            NUMERIC_COMPARISONS(left, right);
        case A_DIVIDE: return left / right;
        case A_MODULO: return left % right;
        }
    }
    __builtin_unreachable();
}

KYOTO_ABI struct kyoto_string *kyoto_format_float(uint64_t bits, int type)
{
    double value = type == TYPE_F32 ? (union number32){.bits = (uint32_t)bits}.value :
                                    (union number64){.bits = bits}.value;
    uint64_t raw = (union number64){.value = value}.bits;
    char bytes[40];
    int length = 0;
    if ((raw >> 63) && value == value)
        bytes[length++] = '-';
    if (value != value)
    {
        bytes[length++] = 'n'; bytes[length++] = 'a'; bytes[length++] = 'n';
    }
    else if ((raw & UINT64_C(0x7fffffffffffffff)) == UINT64_C(0x7ff0000000000000))
    {
        bytes[length++] = 'i'; bytes[length++] = 'n'; bytes[length++] = 'f';
    }
    else if (value == 0)
        bytes[length++] = '0';
    else
    {
        if (value < 0)
            value = -value;
        int exponent = 0;
        while (value >= 10) { value /= 10; exponent++; }
        while (value < 1) { value *= 10; exponent--; }
        uint64_t scale = type == TYPE_F32 ? UINT64_C(1000000) : UINT64_C(100000000000000);
        uint64_t rounded = (uint64_t)(value * (double)scale + 0.5);
        if (rounded == 10 * scale) { rounded /= 10; exponent++; }
        char digits[16];
        int count = 0;
        while (scale)
        {
            digits[count++] = '0' + rounded / scale;
            rounded %= scale;
            scale /= 10;
        }
        while (count > 1 && digits[count - 1] == '0') count--;

        if (exponent < -4 || exponent >= count + 4)
        {
            bytes[length++] = digits[0];
            if (count > 1)
                bytes[length++] = '.';
            for (int i = 1; i < count; i++) bytes[length++] = digits[i];
            bytes[length++] = 'e';
            if (exponent < 0) { bytes[length++] = '-'; exponent = -exponent; }
            if (exponent >= 100) bytes[length++] = '0' + exponent / 100;
            if (exponent >= 10) bytes[length++] = '0' + (exponent / 10) % 10;
            bytes[length++] = '0' + exponent % 10;
        }
        else
        {
            for (int i = exponent < 0 ? exponent : 0; i < count || i <= exponent; i++)
            {
                bytes[length++] = i < 0 || i >= count ? '0' : digits[i];
                if (i == exponent && i + 1 < count)
                    bytes[length++] = '.';
            }
        }
    }
    struct kyoto_string *result = gc_alloc(sizeof(*result) + length);
    char *data = (char *)(result + 1);
    for (int i = 0; i < length; i++) data[i] = bytes[i];
    result->data = data;
    result->size = length;
    return result;
}
