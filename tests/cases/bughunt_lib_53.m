% interp1: duplicate x = discontinuity (linear/nearest only);
% 'left'/'right' select continuity; outside range is NA
assert(interp1([1 1 2], [1 2 3], 1.5) == 2.5);
assert(interp1([0 1 1 2], [0 10 20 30], 1) == 20);
assert(interp1([0 1 1 2], [0 10 20 30], 1, 'linear', 'left') == 10);
assert(interp1([0 1 1 2], [0 10 20 30], 1, 'linear', 'right') == 20);
ok = false; try; interp1([1 1 2], [1 2 3], 1.5, 'spline'); catch; ok = true; end; assert(ok);
assert(isna(interp1([1 2 3], [1 2 3], 0, 'linear', 'left')));
assert(interp1([1 2 3], [10 20 30], 2.5) == 25);
disp('ok bughunt_lib_53')
