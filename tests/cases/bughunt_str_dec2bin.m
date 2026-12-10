s = dec2bin(2^100);
assert(numel(s) == 101);
assert(s(1) == '1');
assert(all(s(2:end) == '0'));
assert(all(dec2bin(5, 8) == '00000101'));
assert(all(dec2hex(255) == 'FF'));
disp('ok bughunt_str_dec2bin');
