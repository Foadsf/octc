X = [1 2 3]; Y = [1 2 3]; Z = [1 2 3; 4 5 6; 7 8 9];
assert(interp2(X, Y, Z, 0, 2, 'spline') == 3);
assert(interp2(X, Y, Z, 0, 2, 'spline', 99) == 99);
assert(interp2(X, Y, Z, 2, 2, 'spline') == 5);
assert(isnan(interp2(X, Y, Z, 0, 2, 'linear')));
disp('ok bughunt_num_67');
