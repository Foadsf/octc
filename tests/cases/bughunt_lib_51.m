% C51: conv valid keeps the imaginary part; integer class preserved
c = conv([1+1i 2], [1 1], 'valid');
assert(abs(c - (3+1i)) < 1e-12);
assert(strcmp(class(conv(int8(1), int8(1))), 'int8'));
assert(conv(int8(2), int8(3)) == 6);
cs = conv([1+1i 2], [1 1], 'same');
assert(abs(cs(1) - (3+1i)) < 1e-12);
assert(isequal(conv([1 2], [1 1]), [1 3 2]));
disp('ok bughunt_lib_51')
