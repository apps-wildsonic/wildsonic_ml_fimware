import argparse
import struct
import zlib
import re

def compute_crc32(data, crc=0):
    '''
    Compute the CRC32 of the given data.
    '''
    for byte in data:
        crc ^= byte
        for _ in range(8):
            crc = (crc >> 1) ^ (0xEDB88320 if (crc & 1) else 0)
    return crc


def create_header(binary_data,
                  magic,
                  version,
                  config_version,
                  flags=0,
                  initial_crc=0):
    '''
    Create a header for the given binary data.
    '''
    offset = 0 # Offset is from the end of the header to the start of the binary data.
    size = len(binary_data)
    crc32 = compute_crc32(data=binary_data, crc=initial_crc)
    reserved = [0, 0]

    if (not re.match(r'^\d+\.\d+\.\d+$', version)):
        raise ValueError('Version number must be in the format "X.Y.Z".')
    else:
        major, minor, patch = version.split('.')

        if (int(major) > 255 or int(minor) > 255 or int(patch) > 255):
            raise ValueError('Version number must be between 0 and 255.')
        if (int(major) < 0 or int(minor) < 0 or int(patch) < 0):
            raise ValueError('Version number must be between 0 and 255.')

        # Each version number is 1 byte, so we need to shift them to the correct position.
        version = (int(major) << 0) | (int(minor) << 8) | (int(patch) << 16)

    # Structure of the header:
    # - magic (4 bytes)
    # - version (4 bytes) (1 byte for major, 1 byte for minor, 1 byte for patch, 1 byte for reserved)
    # - config_version (4 bytes)
    # - flags (4 bytes)
    # - offset (4 bytes)
    # - size (4 bytes)
    # - crc32 (4 bytes)
    # - reserved (8 bytes)
    # - header_crc32 (4 bytes)
    header_list = [magic, version, config_version, flags, offset, size, crc32] + reserved
    header_crc32 = compute_crc32(data=struct.pack('9I', *header_list), crc=initial_crc)

    header = struct.pack('10I', *header_list, header_crc32)
    return header


def prepend_header_to_binary(input_file,
                             output_file,
                             magic,
                             version,
                             config_version,
                             flags=0,
                             initial_crc=0):
    '''
    Prepend a header to the given binary file.
    '''
    with open(input_file, 'rb') as f:
        binary_data = f.read()

    header = create_header(binary_data=binary_data,
                           magic=magic,
                           version=version,
                           config_version=config_version,
                           flags=flags,
                           initial_crc=initial_crc)

    with open(output_file, 'wb') as f:
        f.write(header + binary_data)


if __name__ == '__main__':

    parser = argparse.ArgumentParser(description='Prepend a header to a binary file.')
    parser.add_argument('--input_file', help='The binary file to prepend the header to.', required=True)
    parser.add_argument('--output_file', help='The output file.', required=True)
    parser.add_argument('--magic', type=lambda x: int(x, 0), default=0x17D50F1C, help='The magic number to use in the header.')
    parser.add_argument('--version', type=str, default="0.0.0", help='The version number to use in the header.')
    parser.add_argument('--config_version', type=int, default=1, help='The config version number to use in the header.')
    parser.add_argument('--flags', type=int, default=0, help='The flags to use in the header.')
    parser.add_argument('--initial_crc', type=lambda x: int(x, 0), default=0xAABBCCDD, help='The initial CRC value to use when computing the CRC of the binary data.')
    args = parser.parse_args()

    prepend_header_to_binary(input_file=args.input_file,
                             output_file=args.output_file,
                             magic=args.magic,
                             version=args.version,
                             config_version=args.config_version,
                             flags=args.flags,
                             initial_crc=args.initial_crc)
