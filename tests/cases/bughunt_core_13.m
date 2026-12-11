% C13: cellfun() honours the "ErrorHandler" option.
r = cellfun(@(x) error("boom"), {1 2}, "ErrorHandler", @(e, varargin) 99);
assert(isequal(r, [99 99]))
disp('ok bughunt_core_13')
