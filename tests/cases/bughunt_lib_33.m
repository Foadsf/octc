% C33: vander keeps the imaginary part
v = vander([1+1i 2]);
assert(abs(v(1, 1) - (1+1i)) < 1e-12);
assert(abs(v(2, 1) - 2) < 1e-12);
assert(imag(v(1, 1)) == 1);
assert(imag(v(1, 2)) == 0);
disp('ok bughunt_lib_33')
