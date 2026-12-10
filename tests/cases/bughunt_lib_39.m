% C39: sum/prod honour omitnan/includenan
assert(sum([1 NaN 2], 'omitnan') == 3);
assert(prod([2 NaN 3], 'omitnan') == 6);
assert(isequal(sum([1 NaN; 2 3], 2, 'omitnan'), [1; 5]));
assert(mean([1 NaN 2], 'omitnan') == 1.5);
assert(isnan(sum([1 NaN 2], 'includenan')));
assert(sum([1 NaN 2], 'omitnan', 'all') == 3);
disp('ok bughunt_lib_39')
