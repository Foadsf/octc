% expm keeps the single class for 1x1; Inf diagonal propagates
assert(strcmp(class(expm(single(2))), 'single'));
assert(abs(expm(single(2)) - single(exp(2))) < 1e-4);
E = expm([Inf 0; 0 1]);
assert(E(1, 1) == Inf && E(1, 2) == 0 && E(2, 1) == 0);
assert(abs(E(2, 2) - exp(1)) < 1e-12);
assert(abs(expm([0 0; 0 0])(1, 1) - 1) < 1e-12);
disp('ok bughunt_lib_49')
