% C49: expm keeps the single class for 1x1; no UB cast on Inf norm
assert(strcmp(class(expm(single(2))), 'single'));
assert(abs(expm(single(2)) - single(exp(2))) < 1e-4);
E = expm([Inf 0; 0 1]);
assert(all(all(isnan(E))));
assert(abs(expm([0 0; 0 0])(1, 1) - 1) < 1e-12);
disp('ok bughunt_lib_49')
