% C50: roots of complex-coefficient polynomials (degree <= 2)
r = roots([1 1i 1]);
assert(abs(r(1) - 0.6180339887i) < 1e-9);
assert(abs(r(2) + 1.6180339887i) < 1e-9);
assert(abs(roots([1+1i 2])(1) - (-1+1i)) < 1e-12);
assert(isequal(roots([1 -5 6]), [3; 2]) || isequal(roots([1 -5 6]), [2; 3]));
disp('ok bughunt_lib_50')
