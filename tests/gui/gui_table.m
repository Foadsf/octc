% uitable property round trips; runs unchanged in GNU Octave 11 (qt) and octc
f = figure('Visible', 'off', 'Position', [100 100 520 360]);

% --- defaults
t = uitable(f);
assert(strcmp(get(t, 'Type'), 'uitable'));
assert(strcmp(get(t, 'ColumnName'), 'numbered'));
assert(strcmp(get(t, 'RowName'), 'numbered'));
assert(strcmp(get(t, 'Enable'), 'on'));
assert(isempty(get(t, 'Data')));
assert(isempty(get(t, 'CellEditCallback')));
assert(isempty(get(t, 'CellSelectionCallback')));
assert(get(t, 'Parent') == f);
delete(t);

% --- cell data round trip
d = {'Alpha', 1.5, true; 'Beta', 22, false; 'Gamma', 3, true};
t = uitable(f, 'Data', d, 'Position', [20 20 400 200]);
r = get(t, 'Data');
assert(iscell(r) && isequal(size(r), [3 3]));
assert(isequal(r, d));
assert(ischar(r{2,1}) && isnumeric(r{2,2}) && islogical(r{3,3}));
d{2,2} = 99;
set(t, 'Data', d);
assert(get(t, 'Data'){2,2} == 99);

% --- numeric and logical matrices
set(t, 'Data', magic(4));
assert(isequal(get(t, 'Data'), magic(4)) && isa(get(t, 'Data'), 'double'));
set(t, 'Data', [true false; false true]);
assert(islogical(get(t, 'Data')));
set(t, 'Data', zeros(0, 3));
assert(isequal(size(get(t, 'Data')), [0 3]));
set(t, 'Data', d);

% --- headers, widths, editability, formats
set(t, 'ColumnName', {'Name', 'Value', 'On'});
assert(isequal(get(t, 'ColumnName'), {'Name', 'Value', 'On'}));
set(t, 'ColumnName', 'numbered');
assert(strcmp(get(t, 'ColumnName'), 'numbered'));
set(t, 'RowName', {'a', 'b', 'c'});
assert(isequal(get(t, 'RowName'), {'a', 'b', 'c'}));
set(t, 'RowName', []);
assert(isempty(get(t, 'RowName')));
set(t, 'ColumnWidth', {80, 'auto', 60});
w = get(t, 'ColumnWidth');
assert(iscell(w) && w{1} == 80 && strcmp(w{2}, 'auto') && w{3} == 60);
set(t, 'ColumnWidth', 'auto');
assert(strcmp(get(t, 'ColumnWidth'), 'auto'));
set(t, 'ColumnEditable', [true false true]);
assert(isequal(get(t, 'ColumnEditable'), [true false true]));
set(t, 'ColumnFormat', {'char', 'numeric', 'logical'});
assert(isequal(get(t, 'ColumnFormat'), {'char', 'numeric', 'logical'}));
set(t, 'ColumnFormat', {{'x', 'y', 'z'}, 'short', 'logical'});
cf = get(t, 'ColumnFormat');
assert(iscell(cf{1}) && isequal(cf{1}, {'x', 'y', 'z'}) && strcmp(cf{2}, 'short'));

% --- appearance
set(t, 'FontSize', 12, 'FontName', 'Arial', 'FontWeight', 'bold');
assert(get(t, 'FontSize') == 12 && strcmp(get(t, 'FontName'), 'Arial') && strcmp(get(t, 'FontWeight'), 'bold'));
set(t, 'BackgroundColor', [1 1 0.8; 0.9 0.9 1]);
assert(isequal(get(t, 'BackgroundColor'), [1 1 0.8; 0.9 0.9 1]));
set(t, 'ForegroundColor', [0.2 0.3 0.4]);
assert(isequal(get(t, 'ForegroundColor'), [0.2 0.3 0.4]));
set(t, 'Enable', 'off');
assert(strcmp(get(t, 'Enable'), 'off'));
set(t, 'Enable', 'on');
set(t, 'Position', [10 10 300 150]);
assert(isequal(get(t, 'Position'), [10 10 300 150]));

% --- callbacks are stored as given
cb = @(s, e) disp('x');
set(t, 'CellEditCallback', cb, 'CellSelectionCallback', cb, 'KeyPressFcn', cb);
assert(isequal(get(t, 'CellEditCallback'), cb));
assert(isequal(get(t, 'CellSelectionCallback'), cb));
assert(isequal(get(t, 'KeyPressFcn'), cb));

% --- extent is a 4-element position vector
e = get(t, 'Extent');
assert(numel(e) == 4);

% --- a table inside a panel and under findobj
p = uipanel(f, 'Position', [0.1 0.1 0.8 0.8]);
t2 = uitable(p, 'Data', {1, 2; 3, 4});
assert(get(t2, 'Parent') == p);
assert(any(findobj(f, 'Type', 'uitable') == t2));
close(f);
disp('PASS: gui_table');
