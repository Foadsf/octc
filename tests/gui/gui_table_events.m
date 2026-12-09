% uitable interaction through octc's hidden __gui_inject__ hook (octc only: real Octave has no such hook).
% Geometry: table at [20 20 480 320] in a 520x360 figure -> data area starts at x=51, y=45; cells are 75x24.
f = figure('Visible', 'off', 'Position', [100 100 520 360]);
d = {'Alpha', 1.5, true, 'x'; 'Beta', 22, false, 'y'; 'Gamma', 3, true, 'x'; 'Delta', 4.25, false, 'y'};
sel = @(s, e) setappdata(0, 'tbl_sel', e.Indices);
edt = @(s, e) setappdata(0, 'tbl_edit', {e.Indices, e.PreviousData, e.EditData, e.NewData, e.Error, e.EventName});
t = uitable(f, 'Data', d, 'Position', [20 20 480 320], 'ColumnName', {'Name', 'Value', 'On', 'Pick'}, ...
  'ColumnEditable', true, 'ColumnFormat', {'char', 'numeric', 'logical', {'x', 'y', 'z'}}, ...
  'CellSelectionCallback', sel, 'CellEditCallback', edt);
cx = @(c) 51 + 75 * (c - 1) + 37;
cy = @(r) 45 + 24 * (r - 1) + 12;

% click selects a cell and reports its indices
__gui_inject__(f, 'mousedown', cx(2), cy(2)); __gui_inject__(f, 'mouseup', cx(2), cy(2));
assert(isequal(getappdata(0, 'tbl_sel'), [2 2]));

% arrow keys move the selection, shift extends it
__gui_inject__(f, 'key', 'downarrow');
assert(isequal(getappdata(0, 'tbl_sel'), [3 2]));
__gui_inject__(f, 'key', 'rightarrow', '', 1);
assert(isequal(getappdata(0, 'tbl_sel'), [3 2; 3 3]));

% header click selects the whole column
__gui_inject__(f, 'mousedown', cx(2), 33); __gui_inject__(f, 'mouseup', cx(2), 33);
assert(isequal(getappdata(0, 'tbl_sel'), [(1:4)' 2*ones(4, 1)]));

% typing edits the numeric cell: Return commits
__gui_inject__(f, 'mousedown', cx(2), cy(3)); __gui_inject__(f, 'mouseup', cx(2), cy(3));
__gui_inject__(f, 'key', '8', '8');
__gui_inject__(f, 'key', '5', '5');
__gui_inject__(f, 'key', 'return', '');
ev = getappdata(0, 'tbl_edit');
assert(isequal(ev{1}, [3 2]) && ev{2} == 3 && ev{3} == 85 && ev{4} == 85 && isempty(ev{5}) && strcmp(ev{6}, 'CellEdit'));
dd = get(t, 'Data');
assert(dd{3,2} == 85 && ischar(dd{3,1}) && dd{1,2} == 1.5);

% invalid numeric input reports an error and keeps the value
__gui_inject__(f, 'mousedown', cx(2), cy(1), 1, 2);   % double click starts editing
__gui_inject__(f, 'mouseup', cx(2), cy(1));
__gui_inject__(f, 'key', 'q', 'q');
__gui_inject__(f, 'key', 'return', '');
ev = getappdata(0, 'tbl_edit');
assert(~isempty(ev{5}) && ev{4} == 1.5);
assert(get(t, 'Data'){1,2} == 1.5);

% text cells stay text
__gui_inject__(f, 'mousedown', cx(1), cy(2), 1, 2); __gui_inject__(f, 'mouseup', cx(1), cy(2));
__gui_inject__(f, 'key', 'Z', 'Z');
__gui_inject__(f, 'key', 'return', '');
assert(strcmp(get(t, 'Data'){2,1}, 'Z'));

% clicking the checkbox toggles it
__gui_inject__(f, 'mousedown', cx(3), cy(2)); __gui_inject__(f, 'mouseup', cx(3), cy(2));
ev = getappdata(0, 'tbl_edit');
assert(islogical(ev{4}) && ev{4} == true && ev{2} == false);
assert(get(t, 'Data'){2,3} == true);

% popup column: click opens the list, the item row picks a value
__gui_inject__(f, 'mousedown', cx(4), cy(1)); __gui_inject__(f, 'mouseup', cx(4), cy(1));
__gui_inject__(f, 'mousedown', cx(4), cy(1) + 24 * 3 - 6); __gui_inject__(f, 'mouseup', cx(4), cy(1) + 24 * 3 - 6);
assert(strcmp(get(t, 'Data'){1,4}, 'z'));

% a non-editable column rejects edits
set(t, 'ColumnEditable', [false true true true]);
setappdata(0, 'tbl_edit', []);
__gui_inject__(f, 'mousedown', cx(1), cy(3), 1, 2); __gui_inject__(f, 'mouseup', cx(1), cy(3));
__gui_inject__(f, 'key', 'Q', 'Q'); __gui_inject__(f, 'key', 'return', '');
assert(isempty(getappdata(0, 'tbl_edit')) && strcmp(get(t, 'Data'){3,1}, 'Gamma'));

% many rows scroll with the wheel
set(t, 'Data', num2cell((1:100)' * [1 2 3 4]));
__gui_inject__(f, 'wheel', cx(2), cy(2), -2);
print(f, '-dpng', '-r72', [tempname() '.png']);
close(f);
disp('PASS: gui_table_events');
