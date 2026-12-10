% C44: accumarray 1x2 subs is one 2-D subscript; issparse honoured;
% a function returning a vector errors
assert(isequal(accumarray([1 2], 1), [0 1]));
assert(isequal(size(accumarray([1 2], 1)), [1 2]));
assert(isequal(accumarray([1 2; 3 4], 1), [0 1 0 0; 0 0 0 0; 0 0 0 1]));
assert(issparse(accumarray([1; 2], [10; 20], [], [], [], true)));
ok = false;
try
  accumarray([1; 1], [1; 2], [], @(x) [x(1) x(2)]);
catch
  ok = true;
end
assert(ok);
disp('ok bughunt_lib_44')
