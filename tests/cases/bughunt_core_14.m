% C14: cellfun("ndims", ...) returns the true number of dimensions;
% cellfun("isclass", ...) without a class name errors.
assert(cellfun("ndims", {rand(2, 2, 2)}) == 3)
ok = false;
try
  cellfun("isclass", {1});
catch
  ok = true;
end
assert(ok)
assert(cellfun("isclass", {1}, "double") == 1)
disp('ok bughunt_core_14')
