% Octave: mean honours omitnan/includenan/all; sum/prod reject them
assert(mean([1 NaN 2], 'omitnan') == 1.5);
assert(isnan(mean([1 NaN 2], 'includenan')));
assert(mean([1 2; 3 4], 'all') == 2.5);
ok = false; try; sum([1 NaN 2], 'omitnan'); catch; ok = true; end; assert(ok);
ok = false; try; prod([2 NaN 3], 'omitnan'); catch; ok = true; end; assert(ok);
ok = false; try; sum([1 NaN 2], 'includenan'); catch; ok = true; end; assert(ok);
ok = false; try; sum([1 2], 'all'); catch; ok = true; end; assert(ok);
disp('ok bughunt_lib_39')
