package appbus

import (
	"encoding/binary"
	"errors"
	"net"
	"time"
)

// WaylandSync makes one wl_display.sync round trip on the compositor socket.
// The compositor answers only after dispatching what was already readable,
// so a line written to its identity pipe before this call has been read.
func WaylandSync(socket string, timeout time.Duration) error {
	conn, err := net.DialTimeout("unix", socket, timeout)
	if err != nil {
		return err
	}
	defer conn.Close()
	_ = conn.SetDeadline(time.Now().Add(timeout))
	// wl_display@1.sync(new_id wl_callback@2): header, then the new id.
	var msg [12]byte
	binary.LittleEndian.PutUint32(msg[0:], 1)
	binary.LittleEndian.PutUint32(msg[4:], 12<<16|0)
	binary.LittleEndian.PutUint32(msg[8:], 2)
	if _, err := conn.Write(msg[:]); err != nil {
		return err
	}
	for {
		var head [8]byte
		if _, err := readFull(conn, head[:]); err != nil {
			return err
		}
		object := binary.LittleEndian.Uint32(head[0:])
		word := binary.LittleEndian.Uint32(head[4:])
		size, opcode := int(word>>16), word&0xffff
		if size < 8 || size > 4096 {
			return errors.New("wayland sync: malformed reply")
		}
		body := make([]byte, size-8)
		if _, err := readFull(conn, body); err != nil {
			return err
		}
		if object == 2 && opcode == 0 {
			return nil
		}
		if object == 1 && opcode == 0 {
			return errors.New("wayland sync: protocol error")
		}
	}
}

func readFull(conn net.Conn, b []byte) (int, error) {
	n := 0
	for n < len(b) {
		m, err := conn.Read(b[n:])
		n += m
		if err != nil {
			return n, err
		}
	}
	return n, nil
}
