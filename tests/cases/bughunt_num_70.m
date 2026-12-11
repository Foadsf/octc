pp = spline([1 1 2], [1 2 3]);
assert(isstruct(pp));
assert(isequal(pp.breaks, [1 2]));
assert(any(~isfinite(pp.coefs(:))));
assert(isnan(ppval(pp, 1.5)));
pp = spline([1 2 3], [1 4 9]);
assert(isstruct(pp));
disp('ok bughunt_num_70');
