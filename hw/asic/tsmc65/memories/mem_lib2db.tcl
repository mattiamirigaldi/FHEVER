set lib_files $::env(MEMORIES_LIB_FILES)
set MEMORIES_DB_DIR $::env(MEMORIES_DB_DIR)

proc dbExists {lib_file} {
    global MEMORIES_DB_DIR

    # Strip the name from .lib
    set mem [file rootname $lib_file]
    set path_name [split $mem /]
    set mem_name [lindex $path_name end]
    set db_file [concat $mem_name.db]
    set db_path [file join $MEMORIES_DB_DIR $db_file]
 
    if {[file exists $db_path]} {
        return 1
    } 
 
    return 0
}


foreach mem_lib $lib_files {

    if {[dbExists $mem_lib]} {
        puts "Skipping $mem_lib, db already exists."
        continue
    }

    set mem [file rootname $mem_lib]
    set path_name [split $mem /]
    set mem_name [lindex $path_name end]
    set db_file [concat $mem_name.db]

    puts "Converting $mem_lib into $db_file"
    set libraries [read_lib $mem_lib -return_lib_collection]
    # after 5000
    set library [get_object_name $libraries]
    puts "Writing $library to $MEMORIES_DB_DIR/$db_file"
    write_lib $library -format db -output $MEMORIES_DB_DIR/$db_file
}
exit